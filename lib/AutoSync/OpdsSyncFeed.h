#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace autosync {

struct FeedEntry {
  std::string id, title, author, href, updated;
  size_t length = 0;  // 0 when the acquisition link has no length attribute
};

// Streaming parser: feed() accepts arbitrary chunk boundaries.
class OpdsSyncFeedParser {
 public:
  OpdsSyncFeedParser();
  ~OpdsSyncFeedParser();
  OpdsSyncFeedParser(const OpdsSyncFeedParser&) = delete;
  OpdsSyncFeedParser& operator=(const OpdsSyncFeedParser&) = delete;

  bool feed(const char* data, size_t len);
  bool finish();
  const std::vector<FeedEntry>& entries() const { return books; }
  const std::string& nextHref() const { return next; }

 private:
  static void onStart(void* user, const char* name, const char** attrs);
  static void onEnd(void* user, const char* name);
  static void onText(void* user, const char* s, int len);
  void handleStart(const char* name, const char** attrs);
  void handleEnd(const char* name);
  bool parse(const char* data, size_t len, bool isFinal);

  void* parser = nullptr;
  bool failed = false;
  std::vector<std::string> path;
  std::string text;
  FeedEntry current;
  bool hasEpubLink = false;
  std::vector<FeedEntry> books;
  std::string next;
};

std::string resolveHref(const std::string& baseUrl, const std::string& href);
std::string trim(const std::string& s);

struct SyncedBook {
  std::string id, updated, path;
};

// The state TSV has no escaping, so a tab or newline in any field would split the row.
inline bool tsvSafe(const std::string& value) { return value.find_first_of("\t\n\r") == std::string::npos; }

std::vector<SyncedBook> parseSyncState(const std::string& text);
std::string serializeSyncState(const std::vector<SyncedBook>& books);

// The tracked book with `id`, or nullptr.
SyncedBook* findSyncedBook(std::vector<SyncedBook>& books, const std::string& id);
// Tracks `id` at `path` with `updated`, replacing its row when there is one.
void upsertSyncedBook(std::vector<SyncedBook>& books, const std::string& id, const std::string& updated,
                      const std::string& path);
void forgetSyncedBook(std::vector<SyncedBook>& books, const std::string& id);

// Drops rows the OPDS browser recorded (no date yet) whose id a complete feed did not list: Sync Books
// never updates those, and nothing else would remove them. True when a row was dropped.
bool dropUnlistedUndated(std::vector<SyncedBook>& books, const std::vector<std::string>& listedIds);
constexpr const char* SYNC_STATE_FILE = "/.crosspoint/opds-sync.tsv";

// Only books already on the card are kept up to date; new ones are never downloaded.
// Adopt records an untracked copy whose size matches the feed (or a non-empty one when the feed gives
// no size), or dates a row the OPDS browser recorded with no date; Forget drops a tracked book the
// user deleted from the card. destTracked: another tracked book already owns the file. A renamed book
// keeps its old file name, so a different book may map to it; only an identical size is taken as the
// same book listed under a new id.
enum class BookAction { Skip, Adopt, Forget, Redownload };
BookAction planBook(const FeedEntry& entry, const SyncedBook* previous, std::optional<size_t> destSize,
                    bool previousExists, bool destTracked);

}  // namespace autosync
