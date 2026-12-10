#include "SyncBooksState.h"

#include <HalStorage.h>
#include <Logging.h>
#include <OpdsEntry.h>

#include <algorithm>

#include "OpdsServerStore.h"

namespace autosync {
namespace {

// Every writer stays under the reader's cap, so the file never grows past what loadSyncState can read.
// About 1,700 books at 150 bytes a row; the read lands in PSRAM.
constexpr size_t MAX_STATE_BYTES = 256 * 1024;

}  // namespace

std::optional<std::vector<SyncedBook>> loadSyncState() {
  std::string text;
  if (!Storage.exists(SYNC_STATE_FILE)) return std::vector<SyncedBook>{};
  {
    // readFileToString refuses an empty file, which is what a state with every book forgotten writes.
    HalFile file;
    if (!Storage.openFileForRead("SYNC", SYNC_STATE_FILE, file)) return std::nullopt;
    const size_t size = file.fileSize();
    file.close();
    if (size == 0) return std::vector<SyncedBook>{};
  }
  if (!Storage.readFileToString("SYNC", SYNC_STATE_FILE, MAX_STATE_BYTES, text)) return std::nullopt;
  return parseSyncState(text);
}

bool saveSyncState(const std::vector<SyncedBook>& books) {
  const std::string tmp = std::string(SYNC_STATE_FILE) + ".tmp";
  const std::string text = serializeSyncState(books);
  if (text.size() > MAX_STATE_BYTES) {
    LOG_ERR("SYNC", "%s would exceed %u bytes; not written", SYNC_STATE_FILE, static_cast<unsigned>(MAX_STATE_BYTES));
    return false;
  }
  HalFile file;
  if (!Storage.openFileForWrite("SYNC", tmp.c_str(), file)) {
    LOG_ERR("SYNC", "Cannot write %s", tmp.c_str());
    return false;
  }
  const bool written = file.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) == text.size();
  file.close();
  if (!written || !Storage.replaceFile(tmp.c_str(), SYNC_STATE_FILE)) {
    LOG_ERR("SYNC", "Cannot replace %s", SYNC_STATE_FILE);
    Storage.remove(tmp.c_str());
    return false;
  }
  return true;
}

void rememberDownloadedBook(const OpdsServer& server, const std::string& rawId, const std::string& path) {
  // Trimmed as the Sync Books feed parser trims it. The browser's parser cuts ids at MAX_ID_CHARS, so
  // one that long may be cut and would never match.
  if (rawId.size() >= OpdsLimits::MAX_ID_CHARS) return;
  const std::string id = trim(rawId);
  if (id.empty()) return;
  if (path.empty() || !tsvSafe(id) || !tsvSafe(path)) return;
  if (OPDS_STORE.getCount() == 0) return;
  const OpdsServer& synced = OPDS_STORE.getServers().front();
  if (synced.url != server.url || synced.username != server.username) return;

  std::optional<std::vector<SyncedBook>> loaded = loadSyncState();
  if (!loaded) {
    LOG_ERR("SYNC", "Unreadable %s: download not recorded", SYNC_STATE_FILE);
    return;
  }
  std::vector<SyncedBook>& books = *loaded;
  const auto it = std::find_if(books.begin(), books.end(), [&](const SyncedBook& b) { return b.id == id; });
  if (it == books.end()) {
    books.push_back({id, "", path});
  } else {
    it->updated.clear();
    it->path = path;
  }
  saveSyncState(books);
}

}  // namespace autosync
