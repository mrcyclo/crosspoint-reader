#pragma once

#include <I18n.h>
#include <OpdsSyncFeed.h>

#include <string>
#include <vector>

#include "activities/Activity.h"

// Library "Sync Books": refreshes the books already on the card from the first
// OPDS server's acquisition feed; books not on the card are never downloaded.
// Entries are matched by id against SYNC_STATE_FILE; a changed `updated`
// re-downloads, and a changed destination path (renamed title or author)
// moves the old file and its highlights to the new path, then downloads over it;
// an old copy that cannot be moved is left on the card.
// See autosync::planBook. Each feed page is planned as it arrives, so only the
// books to download are kept.
// A changed book marks the library index dirty. When it brought Wi-Fi up, it
// exits through silentRestart().
class LibrarySyncActivity final : public Activity {
 public:
  LibrarySyncActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("LibrarySync", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return state == State::Downloading; }
  bool preventAutoSleep() override { return state == State::Loading || state == State::Downloading; }
  void render(RenderLock&&) override;

 private:
  enum class State { NoServer, WifiSelection, Loading, Downloading, Failed, Done };

  struct Job {
    autosync::FeedEntry entry;
    autosync::BookAction action;
    std::string dest;
    std::string previousPath;
  };

  State state = State::Loading;
  bool tearDownWifiOnExit = false;
  bool cancelRequested = false;
  bool feedComplete = false;  // the feed walk reached its last page
  StrId failureMessage = StrId::STR_SYNC_FAILED_MSG;

  std::vector<autosync::SyncedBook> synced;
  std::vector<std::string> listedUndated;  // ids of rows the OPDS browser recorded that the feed lists
  bool stateChanged = false;
  size_t feedBooks = 0;
  std::vector<Job> jobs;
  size_t nextJob = 0;
  int updated = 0;
  int failed = 0;
  std::string currentTitle;

  void launchWifiSelection();
  void startSync();
  // False when the state file exists but cannot be read.
  bool loadState();
  // False with `error` set when a feed page cannot be fetched or parsed.
  bool fetchFeed(StrId& error);
  void planEntry(const autosync::FeedEntry& entry);
  void finishPlanning();
  void runNextJob();
  void moveToDest(const Job& job);
  bool downloadBook(const Job& job);
  void pollCancel(bool refreshInput);
  void fail(StrId message);
  void finishSync();
};
