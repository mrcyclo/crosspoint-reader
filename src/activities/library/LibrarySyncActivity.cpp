#include "LibrarySyncActivity.h"

#include <Arduino.h>
#include <Epub.h>
#include <FetchOrigin.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <OpdsTransport.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>

#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "sync/SyncBooksState.h"
#include "util/BookCacheUtils.h"
#include "util/OpdsFeedError.h"
#include "util/OpdsFilename.h"
#include "util/UrlUtils.h"

namespace {

constexpr int MAX_FEED_PAGES = 50;
constexpr int MAX_MESSAGE_LINES = 2;

bool isEpubFile(const std::string& path) {
  uint8_t magic[4] = {0};
  HalFile file;
  if (!Storage.openFileForRead("SYNC", path.c_str(), file)) return false;
  file.read(magic, sizeof(magic));
  file.close();
  return magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 && magic[3] == 4;
}

std::optional<size_t> fileSize(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("SYNC", path.c_str(), file)) return std::nullopt;
  const size_t size = file.fileSize();
  file.close();
  return size;
}

// Feed links can point to any host, and HttpDownloader sends credentials to the URL a request starts from.
// Send the login and custom headers only to the configured server's origin, as OpdsClient does.
freeink::opds::HttpAuth serverAuth(const OpdsServer& server, const std::string& url) {
  freeink::opds::HttpAuth auth;
  if (freeink::fetchOrigin(url) != freeink::fetchOrigin(UrlUtils::ensureProtocol(server.url))) return auth;
  auth.username = server.username;
  auth.password = server.password;
  auth.headers = server.activeCustomHeaders();
  return auth;
}

// Same mapping as the OPDS browser's feedFailureMessage(). It reads the status of HttpDownloader's last request,
// so call it right after the failed fetch.
StrId feedFailureMessage() {
  switch (classifyFeedFailure(HttpDownloader::lastStatus(), HttpDownloader::lastAnswerRedirected())) {
    case OpdsFeedError::Unreachable:
      return StrId::STR_FEED_UNREACHABLE;
    case OpdsFeedError::Unauthorized:
      return StrId::STR_FEED_UNAUTHORIZED;
    case OpdsFeedError::Redirected:
      return StrId::STR_FEED_REDIRECTED;
    case OpdsFeedError::ServerError:
      return StrId::STR_FEED_SERVER_ERROR;
    case OpdsFeedError::Other:
      break;
  }
  return StrId::STR_FETCH_FEED_FAILED;
}

// Text that fits stays on one line at y; longer text (some translations) wraps onto a second line below it.
void drawMessage(const GfxRenderer& renderer, const int y, const int fontId, const char* text,
                 const EpdFontFamily::Style style) {
  const int padding = UITheme::getInstance().getMetrics().contentSidePadding;
  const Rect bounds{padding, y, renderer.getScreenWidth() - 2 * padding,
                    MAX_MESSAGE_LINES * renderer.getLineHeight(fontId)};
  UITheme::drawCenteredWrappedText(renderer, bounds, fontId, text, MAX_MESSAGE_LINES, true, style,
                                   UITheme::TextVerticalAlignment::TOP);
}

}  // namespace

void LibrarySyncActivity::onEnter() {
  Activity::onEnter();
  if (OPDS_STORE.getCount() == 0 || OPDS_STORE.getServers().front().url.empty()) {
    state = State::NoServer;
    requestUpdate();
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    startSync();
    return;
  }
  tearDownWifiOnExit = true;
  launchWifiSelection();
}

void LibrarySyncActivity::onExit() {
  Activity::onExit();
  if (!tearDownWifiOnExit || WiFi.getMode() == WIFI_MODE_NULL) return;
  WiFi.disconnect(false);
  delay(30);
  silentRestart();
}

void LibrarySyncActivity::launchWifiSelection() {
  state = State::WifiSelection;
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput, /*autoConnect=*/true),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) {
                             finish();
                             return;
                           }
                           startSync();
                         });
}

void LibrarySyncActivity::startSync() {
  {
    RenderLock lock(*this);
    state = State::Loading;
  }
  requestUpdate(true);
}

void LibrarySyncActivity::loop() {
  if (state == State::WifiSelection) return;

  if (state == State::Loading) {
    requestUpdateAndWait();
    if (!loadState()) {
      fail(StrId::STR_SYNC_FAILED_MSG);
      return;
    }
    StrId error = StrId::STR_FETCH_FEED_FAILED;
    if (!fetchFeed(error)) {
      fail(error);
      return;
    }
    finishPlanning();
    RenderLock lock(*this);
    state = State::Downloading;
    return;
  }

  if (state == State::Downloading) {
    pollCancel(false);
    if (cancelRequested || nextJob >= jobs.size()) {
      finishSync();
      return;
    }
    runNextJob();
    return;
  }

  int x = 0;
  int y = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
    finish();
  }
}

bool LibrarySyncActivity::loadState() {
  std::optional<std::vector<autosync::SyncedBook>> loaded = autosync::loadSyncState();
  if (!loaded) {
    // Planning from an empty state would rewrite the file without the books it lists.
    LOG_ERR("SYNC", "Unreadable %s", autosync::SYNC_STATE_FILE);
    return false;
  }
  synced = std::move(*loaded);
  return true;
}

bool LibrarySyncActivity::fetchFeed(StrId& error) {
  const OpdsServer& server = OPDS_STORE.getServers().front();
  std::string url = UrlUtils::ensureProtocol(server.url);
  for (int page = 0; page < MAX_FEED_PAGES && !url.empty(); ++page) {
    autosync::OpdsSyncFeedParser parser;
    bool parseOk = true;
    const freeink::opds::HttpAuth auth = serverAuth(server, url);
    const bool fetched = HttpDownloader::fetchUrl(
        url,
        [&parser, &parseOk](const uint8_t* data, const size_t len) {
          parseOk = parser.feed(reinterpret_cast<const char*>(data), len);
          return parseOk;
        },
        auth.username, auth.password, auth.headers);
    if (!fetched || !parseOk || !parser.finish()) {
      LOG_ERR("SYNC", "Feed page %d failed (HTTP %d): %s", page + 1, HttpDownloader::lastStatus(), url.c_str());
      const bool httpFailed = !fetched && parseOk;
      error = httpFailed ? feedFailureMessage() : StrId::STR_PARSE_FEED_FAILED;
      return false;
    }
    for (const auto& entry : parser.entries()) {
      autosync::FeedEntry resolved = entry;
      resolved.href = autosync::resolveHref(url, entry.href);
      planEntry(resolved);
    }
    feedBooks += parser.entries().size();
    url = parser.nextHref().empty() ? std::string() : autosync::resolveHref(url, parser.nextHref());
  }
  feedComplete = url.empty();
  if (!feedComplete) {
    LOG_ERR("SYNC", "Feed paging stopped after %d pages", MAX_FEED_PAGES);
  }
  LOG_INF("SYNC", "Feed has %u books", static_cast<unsigned>(feedBooks));
  return true;
}

void LibrarySyncActivity::planEntry(const autosync::FeedEntry& entry) {
  const autosync::SyncedBook* previous = autosync::findSyncedBook(synced, entry.id);
  if (previous && previous->updated.empty()) {
    listedUndated.push_back(entry.id);
  }
  // A tracked book stays in its file even when the feed renames it: its highlights, bookmarks and cache
  // are stored under that path.
  const std::string dest = previous ? previous->path : opdsDownloadPath(entry.author, entry.title);
  if (!autosync::tsvSafe(entry.id) || !autosync::tsvSafe(entry.updated) || !autosync::tsvSafe(dest)) {
    LOG_ERR("SYNC", "Unstorable entry skipped: %s", entry.id.c_str());
    ++failed;
    return;
  }

  // Only a book with no dated row is compared by size.
  const bool needsSize = !previous || previous->updated.empty();
  const std::optional<size_t> destSize = needsSize ? fileSize(dest) : std::nullopt;
  const bool previousExists = previous && Storage.exists(dest.c_str());
  const bool destTracked =
      !previous &&
      std::any_of(synced.begin(), synced.end(), [&](const autosync::SyncedBook& book) { return book.path == dest; });
  const autosync::BookAction action = autosync::planBook(entry, previous, destSize, previousExists, destTracked);
  switch (action) {
    case autosync::BookAction::Skip:
      break;
    case autosync::BookAction::Adopt:
      autosync::upsertSyncedBook(synced, entry.id, entry.updated, dest);
      stateChanged = true;
      break;
    case autosync::BookAction::Forget:
      autosync::forgetSyncedBook(synced, entry.id);
      stateChanged = true;
      break;
    case autosync::BookAction::Redownload: {
      autosync::FeedEntry kept = entry;
      std::string().swap(kept.author);  // only named the file; jobs stay in memory until the last download
      jobs.push_back({std::move(kept), dest});
      break;
    }
  }
}

void LibrarySyncActivity::finishPlanning() {
  if (feedComplete && autosync::dropUnlistedUndated(synced, listedUndated)) {
    stateChanged = true;
  }
  if (stateChanged) {
    autosync::saveSyncState(synced);
  }
  LOG_INF("SYNC", "%u to download", static_cast<unsigned>(jobs.size()));
}

void LibrarySyncActivity::runNextJob() {
  const Job& job = jobs[nextJob];
  const auto& entry = job.entry;
  {
    RenderLock lock(*this);
    currentTitle = entry.title;
  }
  requestUpdateAndWait();

  const bool ok = downloadBook(job);
  ++nextJob;
  if (cancelRequested) return;
  if (!ok) {
    ++failed;
    return;
  }

  ++updated;
  autosync::upsertSyncedBook(synced, entry.id, entry.updated, job.dest);
  autosync::saveSyncState(synced);
}

// Stages into "<dest>.sync" so a failed or non-EPUB answer never replaces the copy on the card.
bool LibrarySyncActivity::downloadBook(const Job& job) {
  const OpdsServer& server = OPDS_STORE.getServers().front();
  const auto& entry = job.entry;
  const std::string staged = job.dest + ".sync";

  // SD font caches can hold tens of KB the TLS session needs; they repopulate on demand.
  if (auto* fcm = renderer.getFontCacheManager()) {
    RenderLock lock(*this);  // the progress repaint may still be drawing with these caches
    fcm->releaseSdFontCaches();
  }
  if (ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP ||
      ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC) {
    LOG_ERR("SYNC", "Low heap for download (%u free, %u max block)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    return false;
  }

  LOG_INF("SYNC", "Downloading %s -> %s", entry.href.c_str(), job.dest.c_str());
  const freeink::opds::HttpAuth auth = serverAuth(server, entry.href);
  const auto result = HttpDownloader::downloadToFile(
      entry.href, staged, [this](size_t, size_t) { pollCancel(true); }, &cancelRequested, auth.username, auth.password,
      auth.headers);
  if (result != HttpDownloader::OK) {
    LOG_ERR("SYNC", "Download failed (%d): %s", static_cast<int>(result), entry.title.c_str());
    return false;
  }
  if (!isEpubFile(staged)) {
    LOG_ERR("SYNC", "Not an EPUB: %s", entry.title.c_str());
    Storage.remove(staged.c_str());
    return false;
  }
  // The cache folder is named after the file's size and date, so it is found before the file changes.
  const std::string oldCache = Storage.exists(job.dest.c_str()) ? Epub::findCachePath(job.dest, "/.crosspoint") : "";
  if (!Storage.replaceFile(staged.c_str(), job.dest.c_str())) {
    LOG_ERR("SYNC", "Could not move download into place: %s", job.dest.c_str());
    Storage.remove(staged.c_str());
    return false;
  }
  if (!oldCache.empty() && Storage.exists(oldCache.c_str())) Storage.removeDir(oldCache.c_str());
  clearBookCache(job.dest);
  return true;
}

// refreshInput: called from inside a blocking transfer, where the activity loop cannot update input.
void LibrarySyncActivity::pollCancel(const bool refreshInput) {
  if (cancelRequested) return;
  if (refreshInput) {
    mappedInput.update(true);
  }
  int x = 0;
  int y = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasBackGesture() ||
      mappedInput.wasScreenTapped(x, y)) {
    LOG_INF("SYNC", "Cancelled by user");
    cancelRequested = true;
  }
}

void LibrarySyncActivity::fail(const StrId message) {
  RenderLock lock(*this);
  failureMessage = message;
  state = State::Failed;
  requestUpdate();
}

void LibrarySyncActivity::finishSync() {
  const char* suffix = cancelRequested ? " (cancelled)" : "";
  LOG_INF("SYNC", "Done: %d updated, %d failed%s", updated, failed, suffix);
  if (updated > 0) {
    library::markLibraryIndexDirty();
  }
  RenderLock lock(*this);
  state = State::Done;
  requestUpdate(true);
}

void LibrarySyncActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int midY = renderer.getScreenHeight() / 2;

  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_SYNC_BOOKS));

  char line[96];
  const char* hint = tr(STR_BACK);
  switch (state) {
    case State::NoServer:
      drawMessage(renderer, midY, UI_12_FONT_ID,
                  OPDS_STORE.getCount() == 0 ? tr(STR_NO_SERVERS) : tr(STR_NO_SERVER_URL), EpdFontFamily::BOLD);
      break;
    case State::WifiSelection:
    case State::Loading:
      renderer.drawCenteredText(UI_12_FONT_ID, midY, tr(STR_LOADING));
      hint = "";
      break;
    case State::Downloading: {
      const int total = static_cast<int>(jobs.size());
      snprintf(line, sizeof(line), tr(STR_SYNC_BOOKS_DOWNLOADING), static_cast<int>(nextJob + 1), total);
      renderer.drawCenteredText(UI_12_FONT_ID, midY - 20, line, true, EpdFontFamily::BOLD);
      const std::string title =
          renderer.truncatedText(UI_10_FONT_ID, currentTitle.c_str(), pageWidth - 2 * metrics.contentSidePadding);
      renderer.drawCenteredText(UI_10_FONT_ID, midY + 10, title.c_str());
      hint = tr(STR_CANCEL);
      break;
    }
    case State::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, midY - 20, tr(STR_ERROR_MSG), true, EpdFontFamily::BOLD);
      drawMessage(renderer, midY + 10, UI_10_FONT_ID, I18N.get(failureMessage), EpdFontFamily::REGULAR);
      break;
    case State::Done:
      snprintf(line, sizeof(line), tr(STR_SYNC_BOOKS_SUMMARY), updated, failed);
      renderer.drawCenteredText(UI_12_FONT_ID, midY, line, true, EpdFontFamily::BOLD);
      break;
  }

  const auto labels = mappedInput.mapLabels(hint, "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
