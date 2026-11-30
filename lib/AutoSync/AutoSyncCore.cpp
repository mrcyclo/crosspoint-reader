#include "AutoSyncCore.h"

namespace autosync {

bool readRecently(const int64_t nowEpoch, const int64_t stoppedEpoch, const uint32_t windowSeconds) {
  if (nowEpoch <= 0 || stoppedEpoch <= 0 || nowEpoch < stoppedEpoch) return false;
  return nowEpoch - stoppedEpoch < windowSeconds;
}

bool shouldSyncOnOpen(const OpenContext& ctx) {
  return ctx.syncOnOpenEnabled && ctx.hasCredentials && !ctx.silentBoot && !ctx.readRecently;
}

ProgressAction decideProgress(const ReadTimes& times, const int64_t remoteTs) {
  const bool turnedSinceSync = times.turnAt > times.syncedTurnAt;
  const bool remoteChanged = remoteTs > times.serverTs;
  if (remoteChanged && (!turnedSinceSync || remoteTs > times.turnAt)) return ProgressAction::Apply;
  if (turnedSinceSync) return ProgressAction::Push;
  return ProgressAction::None;
}

}  // namespace autosync
