#include "AutoSyncCore.h"

#include <algorithm>

namespace autosync {

bool readRecently(const int64_t nowEpoch, const int64_t stoppedEpoch, const uint32_t windowSeconds) {
  if (nowEpoch <= 0 || stoppedEpoch <= 0 || nowEpoch < stoppedEpoch) return false;
  return nowEpoch - stoppedEpoch < windowSeconds;
}

bool shouldSyncOnOpen(const OpenContext& ctx) {
  return ctx.syncOnOpenEnabled && ctx.hasCredentials && !ctx.skipOnce && !ctx.readRecently;
}

ProgressAction decideProgress(const ReadTimes& times, const int64_t remoteTs) {
  const bool turnedSinceSync = times.turnAt > times.syncedTurnAt;
  const bool remoteChanged = remoteTs > times.serverTs;
  if (remoteChanged && (!turnedSinceSync || remoteTs > times.turnAt)) return ProgressAction::Apply;
  if (turnedSinceSync) return ProgressAction::Push;
  return ProgressAction::None;
}

bool canDecideProgress(const ReadTimes& times, const bool serverHasPosition) {
  return !serverHasPosition || times.serverTs > 0 || times.syncedTurnAt > 0;
}

ReadTimes withPageTurn(ReadTimes times, const int64_t turnAt) {
  times.turnAt = std::max(turnAt, times.turnAt + 1);
  return times;
}

ReadTimes withSync(ReadTimes times, const int64_t serverTs) {
  times.syncedTurnAt = times.turnAt;
  if (serverTs > 0) times.serverTs = serverTs;
  return times;
}

}  // namespace autosync
