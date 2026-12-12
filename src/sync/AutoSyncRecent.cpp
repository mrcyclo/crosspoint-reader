#include "AutoSyncRecent.h"

#include <AutoSyncCore.h>
#include <Fnv1a.h>
#include <HalPowerManager.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <esp_attr.h>

#include <cstdint>

#include "ReadingSessionLog.h"

namespace autosync {
namespace {

constexpr uint32_t LAST_READ_MAGIC = 0x52454144;

struct LastRead {
  uint32_t magic;
  uint32_t pathHash;
  int64_t stoppedAt;
};
RTC_NOINIT_ATTR LastRead lastRead;
std::string skipNextOpenPath;

uint32_t pathHash(const std::string& bookPath) { return fnv1a::hash(bookPath.data(), bookPath.size()); }

}  // namespace

void noteReadingStopped(const std::string& bookPath) {
  const int64_t now = readingSessionLog::clockNow();
  if (now == 0 || bookPath.empty()) {
    lastRead.magic = 0;
    return;
  }
  lastRead.pathHash = pathHash(bookPath);
  lastRead.stoppedAt = now;
  lastRead.magic = LAST_READ_MAGIC;
}

bool bookReadRecently(const std::string& bookPath, const uint32_t windowSeconds) {
  if (lastRead.magic != LAST_READ_MAGIC || lastRead.pathHash != pathHash(bookPath)) return false;
  return readRecently(readingSessionLog::clockNow(), lastRead.stoppedAt, windowSeconds);
}

void skipNextSyncOnOpen(const std::string& bookPath) { skipNextOpenPath = bookPath; }

bool takeSkipNextSyncOnOpen(const std::string& bookPath) {
  const bool skip = !skipNextOpenPath.empty() && skipNextOpenPath == bookPath;
  skipNextOpenPath.clear();
  return skip;
}

bool syncOnOpenWanted(const bool skipOnce, const std::string& bookPath, const bool hasPosition) {
  const uint32_t window = skipWindowSeconds(KOREADER_STORE.getSyncOnOpenSkipMinutes());
  const bool readRecently = hasPosition && bookReadRecently(bookPath, window);
  if (!shouldSyncOnOpen({KOREADER_STORE.getSyncOnOpen(), KOREADER_STORE.hasCredentials(), skipOnce, readRecently})) {
    return false;
  }
  // Only a known low level skips the sync.
  uint16_t battery = 0;
  if (powerManager.readBatteryPercentage(battery) && battery < MIN_SYNC_BATTERY_PERCENT) {
    LOG_INF("AUTOSYNC", "Sync on open skipped: battery %u%% is below %u%%", battery, MIN_SYNC_BATTERY_PERCENT);
    return false;
  }
  return true;
}

}  // namespace autosync
