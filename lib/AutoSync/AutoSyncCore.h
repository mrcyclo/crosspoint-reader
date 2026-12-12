#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace autosync {

constexpr uint32_t SESSION_BUDGET_MS = 15000;

class Deadline {
 public:
  Deadline(uint32_t startMs, uint32_t budgetMs) : startMs(startMs), budgetMs(budgetMs) {}

  bool expired(uint32_t nowMs) const { return nowMs - startMs >= budgetMs; }
  uint32_t remaining(uint32_t nowMs) const { return expired(nowMs) ? 0 : budgetMs - (nowMs - startMs); }

 private:
  uint32_t startMs;
  uint32_t budgetMs;
};

// Reopening the same book within this many minutes of it leaving the screen skips the sync: a short
// break leaves no time to read it elsewhere, and each sync costs a Wi-Fi join and a restart. 0 never skips.
constexpr uint8_t SKIP_MINUTES_CHOICES[] = {0, 5, 10, 15};
constexpr uint8_t DEFAULT_SKIP_MINUTES = 15;
constexpr size_t SKIP_MINUTES_COUNT = sizeof(SKIP_MINUTES_CHOICES) / sizeof(SKIP_MINUTES_CHOICES[0]);

constexpr bool isSkipMinutesChoice(const uint8_t minutes) {
  for (const uint8_t choice : SKIP_MINUTES_CHOICES) {
    if (choice == minutes) return true;
  }
  return false;
}

// The choice after `minutes`, wrapping to the first; an unknown value restarts at the first.
constexpr uint8_t nextSkipMinutes(const uint8_t minutes) {
  for (size_t i = 0; i < SKIP_MINUTES_COUNT; i++) {
    if (SKIP_MINUTES_CHOICES[i] == minutes) return SKIP_MINUTES_CHOICES[(i + 1) % SKIP_MINUTES_COUNT];
  }
  return SKIP_MINUTES_CHOICES[0];
}

// A stored minute value as a choice; one that is not a choice uses the default.
constexpr uint8_t skipMinutes(const uint8_t stored) {
  return isSkipMinutesChoice(stored) ? stored : DEFAULT_SKIP_MINUTES;
}

constexpr uint32_t skipWindowSeconds(const uint8_t stored) { return skipMinutes(stored) * 60u; }

// Epoch seconds; 0 means unknown, which never counts as recent.
bool readRecently(int64_t nowEpoch, int64_t stoppedEpoch, uint32_t windowSeconds);

// Below this battery level Sync On Open does not bring Wi-Fi up, as main.cpp's joinWifiForSleep does not.
constexpr uint16_t MIN_SYNC_BATTERY_PERCENT = 20;

struct OpenContext {
  bool syncOnOpenEnabled;
  bool hasCredentials;
  bool skipOnce;
  bool readRecently;
};
bool shouldSyncOnOpen(const OpenContext& ctx);

// The latest read wins. turnAt and syncedTurnAt are this device's epoch seconds: the last page turn,
// and the turn the last sync covered. serverTs is the server's timestamp of the position that sync
// pushed or applied. 0 means none.
struct ReadTimes {
  int64_t turnAt = 0;
  int64_t syncedTurnAt = 0;
  int64_t serverTs = 0;
};

enum class ProgressAction { None, Apply, Push };

// remoteTs is the server's timestamp for its position, 0 when it has none. A position the server
// received after this device's last sync and after its last page turn is applied; otherwise page
// turns since the last sync are pushed. The two clocks are compared only when both sides changed.
ProgressAction decideProgress(const ReadTimes& times, int64_t remoteTs);
// Until a sync has covered this record, its stamps say nothing about a position the server already
// holds (a cleared cache restarts the book from its first page), so the caller compares positions instead.
bool canDecideProgress(const ReadTimes& times, bool serverHasPosition);

// A reading session turned pages at `turnAt`. A clock restored behind an earlier stamp after power loss
// must still count as a newer turn, so the stamp never goes back.
ReadTimes withPageTurn(ReadTimes times, int64_t turnAt);
// A sync covered the page turns so far. serverTs 0 (a reply with no timestamp) keeps the last known one.
ReadTimes withSync(ReadTimes times, int64_t serverTs);

struct SleepPushContext {
  std::optional<ReadTimes> times;
  bool serverHasPosition;
  int64_t remoteTs;
  float localPercentage;
  float remotePercentage;
};
// Sync On Sleep uploads page turns the server has not seen. A book with no record (no page turned or
// synced here since its cache was built) is uploaded when the server has no position; until a sync
// covers the record, only a position further into the book is uploaded.
bool shouldPushOnSleep(const SleepPushContext& ctx);

// A saved page: start and end are the text offsets where it and the next page begin, when known.
struct PagePosition {
  int spineIndex;
  int page;
  std::optional<uint32_t> start;
  std::optional<uint32_t> end;
};
// A page laid out again (another font or margin) that still shows where the last page began is the same
// place, not a page turn.
bool isPageTurn(const PagePosition& last, const PagePosition& now);

}  // namespace autosync
