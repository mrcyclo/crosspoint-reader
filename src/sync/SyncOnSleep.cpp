#include <CrossPointPosition.h>
#include <Epub.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <ProgressMapper.h>

#include <memory>
#include <optional>
#include <utility>

#include "ReadTimes.h"
#include "SyncEngine.h"

namespace {
struct SleepBook {
  std::string path;
  CrossPointPosition position;
  KOReaderProgress progress;  // filled by prepareSleepSync()
};
// Lives only between the reader's pre-sleep hook and syncOnSleep().
std::optional<SleepBook> sleepBook;
}  // namespace

KOReaderProgress syncEngine::localProgress(const std::string& documentHash, const std::string& bookPath, Epub* epub,
                                           const CrossPointPosition& position, const SavedProgressPosition& saved) {
  KOReaderProgress progress;
  progress.document = documentHash;
  progress.progress = saved.xpath;
  progress.percentage = saved.percentage;

  // Rich position for server profiles that explicitly support the CrossPoint extension.
  // The HTTP client enforces the same boundary before serializing the extension.
  if (KOREADER_STORE.supportsRichProgress()) {
    KOReaderRichPosition pos;
    const float pct = saved.percentage < 0.0f ? 0.0f : saved.percentage > 1.0f ? 1.0f : saved.percentage;
    pos.pctQ = static_cast<uint32_t>(pct * 1000000.0f + 0.5f);
    pos.spineIndex = static_cast<uint16_t>(position.spineIndex);
    pos.pageNumber = static_cast<uint16_t>(position.pageNumber);
    pos.totalPages = static_cast<uint16_t>(position.totalPages > 0 ? position.totalPages : 1);
    if (position.hasParagraphIndex) {
      pos.paragraphIndex = position.paragraphIndex;
    }
    pos.xpath = saved.xpath;
    progress.position = std::move(pos);
  }

  // Optionally include document metadata (KOReader PR #15306)
  if (KOREADER_STORE.getSendMetadata()) {
    KOReaderMetadata meta;
    const auto lastSlash = bookPath.rfind('/');
    meta.filename = (lastSlash != std::string::npos) ? bookPath.substr(lastSlash + 1) : bookPath;
    if (epub) {
      meta.title = epub->getTitle();
      meta.authors = epub->getAuthor();
      if (KOREADER_STORE.supportsExtendedMetadata()) {
        Epub::SyncMetadata syncMetadata;
        if (epub->loadSyncMetadata(syncMetadata)) {
          meta.isbn = std::move(syncMetadata.isbn);
          meta.asin = std::move(syncMetadata.asin);
          meta.series = std::move(syncMetadata.series);
          meta.seriesIndex = syncMetadata.seriesIndex;
        } else {
          LOG_DBG("SYNC", "Could not read extended EPUB metadata; sending core metadata only");
        }
      }
    } else {
      LOG_ERR("SYNC", "Epub unavailable for metadata; sending filename only");
    }
    // Plugin sidecar fields ("<book>.meta.json", written at download time via
    // the catalog sidecar mechanism or /api/plugin-fs) ride along so a custom
    // sync server can route progress by a service book id.
    // A missing sidecar (the common case) leaves extraJson empty.
    Storage.readFileToString("SYNC", bookPath + ".meta.json", 2 * 1024, meta.extraJson);
    progress.metadata = std::move(meta);
  }
  return progress;
}

void syncEngine::noteSleepBook(const std::string& bookPath, const CrossPointPosition& position) {
  sleepBook = SleepBook{bookPath, position, {}};
}

void syncEngine::sleepBookMoved(const std::string& from, const std::string& to) {
  if (sleepBook && sleepBook->path == from) sleepBook->path = to;
}

bool syncEngine::sleepSyncPending() { return sleepBook.has_value(); }

bool syncEngine::prepareSleepSync() {
  if (!sleepBook) return false;
  // Metadata only, as the manual sync does: no CSS, and no cache rebuild when it is missing.
  auto epub = std::make_shared<Epub>(sleepBook->path, "/.crosspoint");
  epub->setupCacheDir();
  if (!epub->load(false, true)) {
    LOG_ERR("SYNC", "Sync on sleep: could not load the book");
    sleepBook.reset();
    return false;
  }
  sleepBook->progress = localProgress("", sleepBook->path, epub.get(), sleepBook->position,
                                      ProgressMapper::toSavedProgress(epub, sleepBook->position));
  return true;
}

void syncEngine::syncOnSleep() {
  if (!sleepBook) return;
  const SleepBook book = std::move(*sleepBook);
  sleepBook.reset();
  KOReaderProgress progress = book.progress;

  LOG_INF("SYNC", "Sync on sleep: contacting the server");
  const Pull remote = pull(book.path, false);
  if (remote.documentHash.empty() || !remote.extensionsSynced) {
    LOG_ERR("SYNC", "Sync on sleep: stopped before progress");
    return;
  }
  // The latest read wins: upload only page turns made since the last sync, and only when the server
  // has not received a later position meanwhile. Until a sync covers this book here, its stamps cannot
  // be weighed against the server's, so it uploads only a position further into the book.
  const bool pulled = remote.result == KOReaderSyncClient::NOT_FOUND || remote.result == KOReaderSyncClient::OK;
  const bool serverHasPosition = remote.result == KOReaderSyncClient::OK;
  const autosync::ReadTimes times = autosync::loadReadTimes(book.path).value_or(autosync::ReadTimes{});
  const int64_t remoteTs = serverHasPosition ? remote.remote.timestamp : 0;
  const bool upload = autosync::canDecideProgress(times, serverHasPosition)
                          ? autosync::decideProgress(times, remoteTs) == autosync::ProgressAction::Push
                          : progress.percentage > remote.remote.percentage;
  if (!pulled || !upload) {
    LOG_INF("SYNC", "Sync on sleep: progress not uploaded (result=%d turn=%lld synced=%lld remote=%lld)", remote.result,
            static_cast<long long>(times.turnAt), static_cast<long long>(times.syncedTurnAt),
            static_cast<long long>(remoteTs));
    return;
  }
  progress.document = remote.documentHash;
  int64_t serverTs = 0;
  const KOReaderSyncClient::Error result = push(progress, &serverTs);
  if (result == KOReaderSyncClient::OK) autosync::noteSynced(book.path, serverTs);
  LOG_INF("SYNC", "Sync on sleep: progress upload result=%d", result);
}
