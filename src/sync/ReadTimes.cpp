#include "ReadTimes.h"

#include <Epub.h>
#include <Epub/Section.h>
#include <HalStorage.h>
#include <Logging.h>

#include "ReadingSessionLog.h"

namespace autosync {
namespace {

constexpr uint32_t MAGIC = 0x52544D31;  // "RTM1"

struct Record {
  uint32_t magic;
  uint32_t reserved;  // keeps the padding before the int64 fields defined on the card
  ReadTimes times;
};

// Position and page turn of the book being read, between its first saved position and the reader's exit.
struct Session {
  std::string bookPath;
  PagePosition position{-1, -1, std::nullopt, std::nullopt};
  bool turned = false;
  int64_t turnAt = 0;
};
Session session;

// Opens the book for its size and modification time, which name the cache folder.
std::string cacheDir(const std::string& bookPath) { return Epub::findCachePath(bookPath, "/.crosspoint"); }

std::string recordPath(const std::string& dir) { return dir + "/read-times.bin"; }

std::optional<ReadTimes> loadFrom(const std::string& dir) {
  const std::string path = recordPath(dir);
  if (!Storage.exists(path.c_str())) return std::nullopt;
  Record record{};
  HalFile file;
  if (!Storage.openFileForRead("SYNC", path, file)) return std::nullopt;
  const bool complete = file.read(&record, sizeof(record)) == static_cast<int>(sizeof(record));
  file.close();
  if (!complete || record.magic != MAGIC) return std::nullopt;
  return record.times;
}

template <typename Update>
void updateReadTimes(const std::string& bookPath, Update update) {
  const std::string dir = cacheDir(bookPath);
  // A cleared cache took the position with it; recreating the folder for this record alone would
  // hide that from the next sync.
  if (!Storage.exists(dir.c_str())) return;
  const Record record{MAGIC, 0, update(loadFrom(dir).value_or(ReadTimes{}))};
  HalFile file;
  if (!Storage.openFileForWrite("SYNC", recordPath(dir), file)) return;
  if (file.write(&record, sizeof(record)) != sizeof(record)) {
    LOG_ERR("SYNC", "Could not write read times for %s", bookPath.c_str());
  }
  file.close();
}

}  // namespace

std::optional<ReadTimes> loadReadTimes(const std::string& bookPath) { return loadFrom(cacheDir(bookPath)); }

void notePositionUnread(const std::string& bookPath) {
  const std::string dir = cacheDir(bookPath);
  if (!Storage.exists((dir + "/progress.bin").c_str())) return;
  const std::string path = recordPath(dir);
  if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) {
    LOG_ERR("SYNC", "Could not remove read times for %s", bookPath.c_str());
  }
}

void notePositionSaved(const std::string& bookPath, const int spineIndex, const int page,
                       const std::optional<uint32_t> offset, const Section* section) {
  std::optional<uint32_t> end;
  if (offset && section && page + 1 < section->pageCount) {
    end = section->getVisibleTextOffsetForPage(static_cast<uint16_t>(page + 1));
  }
  const PagePosition position{spineIndex, page, offset, end};
  if (session.bookPath != bookPath) {
    session = Session{bookPath, position, false, 0};
    return;
  }
  const bool turned = isPageTurn(session.position, position);
  session.position = position;
  if (!turned) return;
  session.turned = true;
  const int64_t now = readingSessionLog::clockNow();
  if (now != 0) session.turnAt = now;
}

void flushPageTurn() {
  const Session ended = session;
  session = Session{};
  if (!ended.turned) return;
  updateReadTimes(ended.bookPath, [&](const ReadTimes& times) { return withPageTurn(times, ended.turnAt); });
}

void noteSynced(const std::string& bookPath, const int64_t serverTs) {
  updateReadTimes(bookPath, [&](const ReadTimes& times) { return withSync(times, serverTs); });
}

}  // namespace autosync
