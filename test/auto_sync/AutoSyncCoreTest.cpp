#include <gtest/gtest.h>

#include "AutoSyncCore.h"

using namespace autosync;

TEST(DeadlineTest, ExpiresAfterBudget) {
  Deadline d(1000, 15000);
  EXPECT_FALSE(d.expired(15999));
  EXPECT_TRUE(d.expired(16000));
}

TEST(DeadlineTest, WrapSafe) {
  Deadline d(0xFFFFF000u, 15000);
  EXPECT_FALSE(d.expired(0x00002000u));
  EXPECT_TRUE(d.expired(0x00003000u));
}

TEST(DeadlineTest, RemainingCountsDownToZero) {
  Deadline d(1000, 15000);
  EXPECT_EQ(d.remaining(1000), 15000u);
  EXPECT_EQ(d.remaining(11000), 5000u);
  EXPECT_EQ(d.remaining(16000), 0u);
  EXPECT_EQ(d.remaining(99999), 0u);
}

TEST(AutoSyncPolicyTest, SkipsOnce) { EXPECT_FALSE(shouldSyncOnOpen({true, true, true, false})); }

TEST(AutoSyncPolicyTest, SkipsWhenDisabled) {
  EXPECT_FALSE(shouldSyncOnOpen({false, true, false, false}));
  EXPECT_FALSE(shouldSyncOnOpen({true, false, false, false}));
}

TEST(AutoSyncPolicyTest, SyncsOnNormalOpen) { EXPECT_TRUE(shouldSyncOnOpen({true, true, false, false})); }

TEST(AutoSyncPolicyTest, SkipsWhenReadRecently) { EXPECT_FALSE(shouldSyncOnOpen({true, true, false, true})); }

constexpr uint32_t WINDOW = 15 * 60;

TEST(RecentReadTest, InsideWindowIsRecent) {
  EXPECT_TRUE(readRecently(1'800'000'000, 1'800'000'000, WINDOW));
  EXPECT_TRUE(readRecently(1'800'000'000 + WINDOW - 1, 1'800'000'000, WINDOW));
}

TEST(RecentReadTest, WindowEndIsNotRecent) {
  EXPECT_FALSE(readRecently(1'800'000'000 + WINDOW, 1'800'000'000, WINDOW));
}

TEST(RecentReadTest, ZeroWindowNeverSkips) { EXPECT_FALSE(readRecently(1'800'000'000, 1'800'000'000, 0)); }

TEST(RecentReadTest, UnknownOrBackwardClockIsNotRecent) {
  EXPECT_FALSE(readRecently(0, 1'800'000'000, WINDOW));
  EXPECT_FALSE(readRecently(1'800'000'000, 0, WINDOW));
  EXPECT_FALSE(readRecently(1'800'000'000, 1'800'000'060, WINDOW));
}

TEST(SkipMinutesTest, CyclesThroughChoices) {
  EXPECT_EQ(nextSkipMinutes(0), 5);
  EXPECT_EQ(nextSkipMinutes(5), 10);
  EXPECT_EQ(nextSkipMinutes(10), 15);
  EXPECT_EQ(nextSkipMinutes(15), 0);
  EXPECT_EQ(nextSkipMinutes(7), 0);
}

TEST(SkipMinutesTest, OnlyListedValuesAreChoices) {
  EXPECT_TRUE(isSkipMinutesChoice(0));
  EXPECT_TRUE(isSkipMinutesChoice(15));
  EXPECT_FALSE(isSkipMinutesChoice(7));
  EXPECT_TRUE(isSkipMinutesChoice(DEFAULT_SKIP_MINUTES));
}

TEST(SkipMinutesTest, UnknownValuesUseTheDefault) {
  EXPECT_EQ(skipMinutes(10), 10);
  EXPECT_EQ(skipMinutes(7), DEFAULT_SKIP_MINUTES);
}

TEST(SkipMinutesTest, WindowUsesDefaultForUnknownValues) {
  EXPECT_EQ(skipWindowSeconds(0), 0u);
  EXPECT_EQ(skipWindowSeconds(10), 600u);
  EXPECT_EQ(skipWindowSeconds(7), DEFAULT_SKIP_MINUTES * 60u);
}

TEST(ProgressDecisionTest, NothingToDoWhenNeitherSideChanged) {
  EXPECT_EQ(decideProgress({100, 100, 500}, 500), ProgressAction::None);
}

TEST(ProgressDecisionTest, PushesTurnsSinceTheLastSync) {
  EXPECT_EQ(decideProgress({200, 100, 500}, 500), ProgressAction::Push);
}

TEST(ProgressDecisionTest, PushesWhenTheServerHasNoPosition) {
  EXPECT_EQ(decideProgress({200, 0, 0}, 0), ProgressAction::Push);
  EXPECT_EQ(decideProgress({0, 0, 0}, 0), ProgressAction::None);
}

TEST(ProgressDecisionTest, AppliesANewerServerPositionWithoutLocalTurns) {
  EXPECT_EQ(decideProgress({100, 100, 500}, 600), ProgressAction::Apply);
  EXPECT_EQ(decideProgress({0, 0, 0}, 600), ProgressAction::Apply);
}

TEST(ProgressDecisionTest, BothChangedTheLaterReadWins) {
  EXPECT_EQ(decideProgress({700, 100, 500}, 600), ProgressAction::Push);
  EXPECT_EQ(decideProgress({550, 100, 500}, 600), ProgressAction::Apply);
}

TEST(ProgressDecisionTest, OwnPushIsNotARemoteChange) {
  // After a push the server's stamp for it is recorded, so the next pull returns the same stamp.
  EXPECT_EQ(decideProgress({200, 200, 600}, 600), ProgressAction::None);
}

TEST(ProgressDecisionTest, AnEmptyServerAfterAResetKeepsTheDevicePosition) {
  EXPECT_EQ(decideProgress({200, 200, 600}, 0), ProgressAction::None);
}

TEST(ProgressDecisionTest, ARecordNeverSyncedDefersToAServerPosition) {
  EXPECT_FALSE(canDecideProgress({200, 0, 0}, true));
}

TEST(ProgressDecisionTest, ARecordNeverSyncedDecidesWhenTheServerHasNone) {
  EXPECT_TRUE(canDecideProgress({200, 0, 0}, false));
}

TEST(ProgressDecisionTest, ASyncedRecordDecides) {
  EXPECT_TRUE(canDecideProgress({200, 100, 500}, true));
  EXPECT_TRUE(canDecideProgress({100, 100, 0}, true));
}

TEST(ProgressDecisionTest, AnUploadWithoutTimestampBeforeAnyTurnLeavesTheRecordUndecided) {
  EXPECT_FALSE(canDecideProgress(withSync({}, 0), true));
}

TEST(ReadTimesTest, PageTurnTakesTheNewStamp) {
  const ReadTimes t = withPageTurn({100, 100, 500}, 200);
  EXPECT_EQ(t.turnAt, 200);
  EXPECT_EQ(t.syncedTurnAt, 100);
  EXPECT_EQ(t.serverTs, 500);
}

TEST(ReadTimesTest, PageTurnBehindALaggingClockStillCounts) {
  const ReadTimes t = withPageTurn({300, 300, 500}, 250);
  EXPECT_EQ(t.turnAt, 301);
  EXPECT_EQ(decideProgress(t, 500), ProgressAction::Push);
}

TEST(ReadTimesTest, SyncCoversTurnsAndKeepsAKnownStamp) {
  const ReadTimes synced = withSync({300, 100, 500}, 600);
  EXPECT_EQ(synced.syncedTurnAt, 300);
  EXPECT_EQ(synced.serverTs, 600);
  EXPECT_EQ(withSync({300, 100, 500}, 0).serverTs, 500);
}

TEST(ShouldPushOnSleepTest, NoRecordAndNoServerPositionPushes) {
  EXPECT_TRUE(shouldPushOnSleep({std::nullopt, false, 0, 0.1f, 0.0f}));
}

TEST(ShouldPushOnSleepTest, NoRecordComparesPositionsWhenServerHasOne) {
  EXPECT_TRUE(shouldPushOnSleep({std::nullopt, true, 100, 0.5f, 0.4f}));
  EXPECT_FALSE(shouldPushOnSleep({std::nullopt, true, 100, 0.3f, 0.4f}));
}

TEST(ShouldPushOnSleepTest, RecordWithoutTurnsAndNoServerPositionStays) {
  const ReadTimes synced{100, 100, 50};
  EXPECT_FALSE(shouldPushOnSleep({synced, false, 0, 0.5f, 0.0f}));
}

TEST(ShouldPushOnSleepTest, RecordDecidesByTime) {
  const ReadTimes turned{200, 100, 50};
  EXPECT_TRUE(shouldPushOnSleep({turned, true, 50, 0.1f, 0.9f}));
  EXPECT_FALSE(shouldPushOnSleep({turned, true, 300, 0.9f, 0.1f}));
}

TEST(ShouldPushOnSleepTest, RecordNotCoveredBySyncComparesPositions) {
  const ReadTimes turnedOnly{200, 0, 0};
  EXPECT_TRUE(shouldPushOnSleep({turnedOnly, true, 300, 0.5f, 0.4f}));
  EXPECT_FALSE(shouldPushOnSleep({turnedOnly, true, 300, 0.3f, 0.4f}));
}

TEST(IsPageTurnTest, OtherChapterTurns) { EXPECT_TRUE(isPageTurn({1, 3, 100, 200}, {2, 0, 0, 50})); }

TEST(IsPageTurnTest, NextAndPreviousPagesTurn) {
  EXPECT_TRUE(isPageTurn({1, 3, 100, 200}, {1, 4, 200, 300}));
  EXPECT_TRUE(isPageTurn({1, 3, 100, 200}, {1, 2, 0, 100}));
}

TEST(IsPageTurnTest, RelaidPageShowingTheLastStartDoesNotTurn) {
  EXPECT_FALSE(isPageTurn({1, 3, 100, 200}, {1, 5, 90, 140}));
  EXPECT_FALSE(isPageTurn({1, 3, 100, 200}, {1, 2, 60, std::nullopt}));
  EXPECT_FALSE(isPageTurn({1, 3, 100, 200}, {1, 3, 100, 200}));
}

TEST(IsPageTurnTest, WithoutOffsetsComparesPages) {
  EXPECT_TRUE(isPageTurn({1, 3, std::nullopt, std::nullopt}, {1, 4, 200, 300}));
  EXPECT_FALSE(isPageTurn({1, 3, std::nullopt, std::nullopt}, {1, 3, std::nullopt, std::nullopt}));
}

TEST(IsPageTurnTest, MixedOffsetsComparePages) {
  EXPECT_TRUE(isPageTurn({1, 3, 100, 200}, {1, 4, std::nullopt, std::nullopt}));
  EXPECT_FALSE(isPageTurn({1, 3, std::nullopt, std::nullopt}, {1, 3, 100, 200}));
}

TEST(IsPageTurnTest, LeavingAnImageOnlyPageTurns) {
  EXPECT_TRUE(isPageTurn({1, 0, 0, 0}, {1, 1, 0, 120}));
  EXPECT_FALSE(isPageTurn({1, 0, 0, 0}, {1, 0, 0, 0}));
}
