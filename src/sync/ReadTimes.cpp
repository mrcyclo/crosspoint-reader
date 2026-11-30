#include "ReadTimes.h"

#include <Fnv1a.h>
#include <HalStorage.h>
#include <Logging.h>
#include <TrustedTime.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>

namespace autosync {
namespace {

constexpr const char* DIR = "/.crosspoint/read-times";
constexpr uint32_t MAGIC = 0x52544D31;  // "RTM1"

struct Record {
  uint32_t magic;
  uint32_t reserved;  // keeps the padding before the int64 fields defined on the card
  ReadTimes times;
};

// Position and page turn of the book being read, between its first saved position and the reader's exit.
struct Session {
  std::string bookPath;
  int spineIndex = -1;
  int pageNumber = -1;
  int64_t turnAt = 0;
};
Session session;

std::string recordPath(const std::string& bookPath) {
  char name[16];
  snprintf(name, sizeof(name), "/%08" PRIx32 ".bin", fnv1a::hash(bookPath.data(), bookPath.size()));
  return std::string(DIR) + name;
}

void saveReadTimes(const std::string& bookPath, const ReadTimes& times) {
  if (!Storage.ensureDirectoryExists(DIR)) return;
  const Record record{MAGIC, 0, times};
  HalFile file;
  if (!Storage.openFileForWrite("SYNC", recordPath(bookPath), file)) return;
  if (file.write(&record, sizeof(record)) != sizeof(record)) {
    LOG_ERR("SYNC", "Could not write read times for %s", bookPath.c_str());
  }
  file.close();
}

}  // namespace

std::optional<ReadTimes> loadReadTimes(const std::string& bookPath) {
  const std::string path = recordPath(bookPath);
  if (!Storage.exists(path.c_str())) return std::nullopt;
  Record record{};
  HalFile file;
  if (!Storage.openFileForRead("SYNC", path, file)) return std::nullopt;
  const bool complete = file.read(&record, sizeof(record)) == static_cast<int>(sizeof(record));
  file.close();
  if (!complete || record.magic != MAGIC) return std::nullopt;
  return record.times;
}

void readTimesMoved(const std::string& from, const std::string& to) {
  if (session.bookPath == from) session.bookPath = to;
  const std::string oldPath = recordPath(from);
  const std::string newPath = recordPath(to);
  if (!Storage.exists(oldPath.c_str())) return;
  if (Storage.exists(newPath.c_str())) Storage.remove(newPath.c_str());
  if (!Storage.rename(oldPath.c_str(), newPath.c_str())) {
    LOG_ERR("SYNC", "Could not move read times %s -> %s", from.c_str(), to.c_str());
  }
}

void notePositionSaved(const std::string& bookPath, const int spineIndex, const int pageNumber) {
  if (session.bookPath != bookPath) {
    session = Session{bookPath, spineIndex, pageNumber, 0};
    return;
  }
  if (session.spineIndex == spineIndex && session.pageNumber == pageNumber) return;
  session.spineIndex = spineIndex;
  session.pageNumber = pageNumber;
  const int64_t now = trustedtime::trustedNow();
  if (now != 0) session.turnAt = now;
}

void flushPageTurn() {
  const Session ended = session;
  session = Session{};
  if (ended.turnAt == 0) return;
  ReadTimes times = loadReadTimes(ended.bookPath).value_or(ReadTimes{});
  // A clock restored behind an earlier stamp after power loss must still count this session's turns.
  times.turnAt = std::max(ended.turnAt, times.turnAt + 1);
  saveReadTimes(ended.bookPath, times);
}

void noteSynced(const std::string& bookPath, const int64_t serverTs) {
  ReadTimes times = loadReadTimes(bookPath).value_or(ReadTimes{});
  times.syncedTurnAt = times.turnAt;
  if (serverTs > 0) times.serverTs = serverTs;
  saveReadTimes(bookPath, times);
}

}  // namespace autosync
