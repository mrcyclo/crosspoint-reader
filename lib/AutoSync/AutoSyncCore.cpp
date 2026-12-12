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

bool shouldPushOnSleep(const SleepPushContext& ctx) {
  if (!ctx.times && !ctx.serverHasPosition) return true;
  const ReadTimes record = ctx.times.value_or(ReadTimes{});
  if (!canDecideProgress(record, ctx.serverHasPosition)) return ctx.localPercentage > ctx.remotePercentage;
  return decideProgress(record, ctx.remoteTs) == ProgressAction::Push;
}

bool isPageTurn(const PagePosition& last, const PagePosition& now) {
  if (last.spineIndex != now.spineIndex) return true;
  if (!last.start || !now.start) return last.page != now.page;
  // An image-only page has no text, so it begins where the next page does.
  if (last.end && *last.end == *last.start) return last.page != now.page;
  const bool showsLastStart = *now.start <= *last.start && (!now.end || *last.start < *now.end);
  return !showsLastStart;
}

}  // namespace autosync
