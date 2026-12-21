// The power-on span id and the time-state API.
#include <HalClock.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstring>

#include "ClockPolicy.h"
#include "ManualClock.h"
#include "TimeSource.h"
#include "TimeState.h"

namespace {
constexpr int64_t SYNCED_TIME = 1800000000;
constexpr int64_t CHIP_UNSET = 946684800;  // an unset chip answers 2000-01-01

void powerLoss() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
}

class TimeStateTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_random::next = 0xABCD1234;
    fake::now = 0;
    fake::rawTime = 400;  // a never-synced clock counts from near 0
    fake::chipNow = 0;
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    fake::keepsClock = false;
    powerLoss();
  }

  void TearDown() override { fake::keepsClock = false; }

  // The clock kept running after a sync at SYNCED_TIME; `after` seconds later it reads SYNCED_TIME + after.
  static void syncedThenWait(int64_t after) {
    fake::now = SYNCED_TIME;
    timeSource::recordStep(400, SYNCED_TIME);
    fake::rawTime = SYNCED_TIME + after;
    fake::now = fake::rawTime;
  }
};
}  // namespace

TEST_F(TimeStateTest, EveryPowerOnIsANewSpan) {
  const uint32_t first = timeSource::snapshot().span;
  powerLoss();
  const uint32_t second = timeSource::snapshot().span;
  powerLoss();
  const uint32_t third = timeSource::snapshot().span;
  EXPECT_NE(first, 0u);
  EXPECT_EQ(second, first + 1);
  EXPECT_EQ(third, second + 1);
}

TEST_F(TimeStateTest, DeepSleepKeepsTheSpan) {
  const uint32_t span = timeSource::snapshot().span;
  timeSource::begin();
  timeSource::begin();
  EXPECT_EQ(timeSource::snapshot().span, span);
  EXPECT_EQ(fake_nvs::storedSpan, span);  // the counter was not touched
}

TEST_F(TimeStateTest, DeepSleepWhileNeverSyncedKeepsTheSpanEvenThoughTheClockLooksLikeABoot) {
  ASSERT_EQ(timeState::now().state, timeState::State::NeverSynced);
  const uint32_t span = timeSource::snapshot().span;
  fake::rawTime = 90000;  // the clock kept running through the sleep, still far from a date; begin() never reads it
  timeSource::begin();
  EXPECT_EQ(timeSource::snapshot().span, span);
}

TEST_F(TimeStateTest, ASpanOutlivesTheSyncInIt) {
  const uint32_t span = timeSource::snapshot().span;
  timeSource::recordStep(500, SYNCED_TIME);
  timeSource::begin();
  EXPECT_EQ(timeSource::snapshot().span, span);
  powerLoss();
  EXPECT_NE(timeSource::snapshot().span, span);
  EXPECT_FALSE(timeSource::snapshot().synced);
}

TEST_F(TimeStateTest, ASpanIdFromARandomWordWhenNvsCannotBeOpened) {
  fake_nvs::opens = false;
  powerLoss();
  EXPECT_EQ(timeSource::snapshot().span, 0xABCD1234u);
}

TEST_F(TimeStateTest, ASpanIdFromARandomWordWhenTheCounterCannotBeWritten) {
  const uint32_t before = fake_nvs::storedSpan;
  fake_nvs::writes = false;
  powerLoss();
  EXPECT_EQ(timeSource::snapshot().span, 0xABCD1234u);
  EXPECT_EQ(fake_nvs::storedSpan, before);
}

TEST_F(TimeStateTest, NeverSyncedHasNoKnownTime) {
  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, timeState::State::NeverSynced);
  EXPECT_EQ(info.knownNow, 0);
}

TEST_F(TimeStateTest, EstimatedWhenOnlyTheFloorIsKnown) {
  fake::now = SYNCED_TIME;  // a floor was restored at boot
  fake::rawTime = SYNCED_TIME + 120;
  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, timeState::State::Estimated);
  EXPECT_EQ(info.knownNow, SYNCED_TIME + 120);
}

TEST_F(TimeStateTest, TrustedAfterSntpThisPowerOn) {
  fake::now = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME + 5;
  timeSource::recordStep(400, SYNCED_TIME);
  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, timeState::State::Trusted);
  EXPECT_EQ(info.knownNow, SYNCED_TIME + 5);
}

TEST_F(TimeStateTest, TrustedWithAPlausibleChipAndNoSntp) {
  fake::chipNow = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME + 1;
  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, timeState::State::Trusted);
  EXPECT_EQ(info.knownNow, SYNCED_TIME + 1);
}

TEST_F(TimeStateTest, AChipWithNoPlausibleDateIsNotTrusted) {
  fake::chipNow = CHIP_UNSET;
  EXPECT_EQ(timeState::now().state, timeState::State::NeverSynced);
  fake::now = SYNCED_TIME;
  EXPECT_EQ(timeState::now().state, timeState::State::Estimated);
  timeSource::recordStep(400, SYNCED_TIME);  // network time repairs it for the rest of the power-on
  EXPECT_EQ(timeState::now().state, timeState::State::Trusted);
}

TEST_F(TimeStateTest, ThePowerLossReturnsTheStateToWhatTheFloorAllows) {
  fake::now = SYNCED_TIME;
  timeSource::recordStep(400, SYNCED_TIME);
  ASSERT_EQ(timeState::now().state, timeState::State::Trusted);
  powerLoss();  // the floor survives in NVS; the SNTP record does not
  EXPECT_EQ(timeState::now().state, timeState::State::Estimated);
}

TEST_F(TimeStateTest, ClassifyCoversEveryInputCombination) {
  using timeState::State;
  for (int bits = 0; bits < 8; ++bits) {
    const timeState::Inputs in{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, 1234, false, 0};
    const timeState::Info info = timeState::classify(in);
    if (in.sntpThisPowerOn || in.chipPlausible) {
      EXPECT_EQ(info.state, State::Trusted) << bits;
      EXPECT_EQ(info.knownNow, 1234) << bits;
    } else if (in.floorKnown) {
      EXPECT_EQ(info.state, State::Estimated) << bits;
      EXPECT_EQ(info.knownNow, 1234) << bits;
    } else {
      EXPECT_EQ(info.state, State::NeverSynced) << bits;
      EXPECT_EQ(info.knownNow, 0) << bits;
    }
  }
}

TEST_F(TimeStateTest, ClassifyReadsTheManualTimeWhenNoNetworkTimeHasSetTheClock) {
  using timeState::State;
  constexpr int64_t MANUAL = 1800003600;
  for (int bits = 0; bits < 8; ++bits) {
    const timeState::Inputs in{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, 1234, true, MANUAL};
    const timeState::Info info = timeState::classify(in);
    if (in.sntpThisPowerOn) {
      EXPECT_EQ(info.state, State::Trusted) << bits;
      EXPECT_EQ(info.knownNow, 1234) << bits;
      EXPECT_FALSE(info.manual) << bits;
    } else {
      EXPECT_EQ(info.state, in.chipPlausible ? State::Trusted : State::Estimated) << bits;
      EXPECT_EQ(info.knownNow, MANUAL) << bits;
      EXPECT_TRUE(info.manual) << bits;
    }
  }
}

TEST_F(TimeStateTest, ClassifyWithoutAManualTimeIsNotManual) {
  const timeState::Info info = timeState::classify(timeState::Inputs{false, false, true, 1234, false, 99});
  EXPECT_FALSE(info.manual);
  EXPECT_EQ(info.knownNow, 1234);
}

TEST_F(TimeStateTest, DateEpochIsFalseWhileNeverSynced) {
  int64_t out = 0;
  EXPECT_FALSE(timeState::chipDate(out));
  EXPECT_FALSE(timeState::dateEpoch(out));
}

TEST_F(TimeStateTest, DateEpochTakesKnownNowWhenOnlyTheFloorIsKnown) {
  fake::now = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME + 120;
  int64_t out = 0;
  EXPECT_FALSE(timeState::chipDate(out));
  ASSERT_TRUE(timeState::dateEpoch(out));
  EXPECT_EQ(out, SYNCED_TIME + 120);
}

TEST_F(TimeStateTest, DateEpochPrefersAPlausibleChipToKnownNow) {
  fake::chipNow = SYNCED_TIME + 3 * 86400;
  fake::rawTime = SYNCED_TIME;
  int64_t out = 0;
  ASSERT_TRUE(timeState::chipDate(out));
  EXPECT_EQ(out, SYNCED_TIME + 3 * 86400);
  ASSERT_TRUE(timeState::dateEpoch(out));
  EXPECT_EQ(out, SYNCED_TIME + 3 * 86400);
}

TEST_F(TimeStateTest, DateEpochPrefersAnActiveManualTimeToTheChip) {
  fake::chipNow = SYNCED_TIME;
  fake::now = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(SYNCED_TIME + 3 * 3600, generation), manualClock::Set::SET);
  int64_t out = 0;
  EXPECT_FALSE(timeState::chipDate(out));  // an NVS record: the chip is known wrong
  ASSERT_TRUE(timeState::dateEpoch(out));
  EXPECT_EQ(out, SYNCED_TIME + 3 * 3600);
}

TEST_F(TimeStateTest, DateEpochFallsBackToKnownNowWhenACheckedRecordHoldsTheChipBack) {
  fake::chipNow = SYNCED_TIME - 2 * 86400;
  fake::now = fake::chipNow;
  fake::rawTime = fake::chipNow;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(SYNCED_TIME - 30, generation), manualClock::Set::SET);
  fake::now = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME;
  timeSource::recordStep(SYNCED_TIME - 2 * 86400, SYNCED_TIME);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  int64_t out = 0;
  EXPECT_FALSE(timeState::chipDate(out));
  ASSERT_TRUE(timeState::dateEpoch(out));
  EXPECT_EQ(out, SYNCED_TIME);
}

TEST_F(TimeStateTest, AChipHeldBackByAVoidManualRecordIsNotTrusted) {
  fake::chipNow = SYNCED_TIME;
  fake::now = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(SYNCED_TIME + 3 * 3600, generation), manualClock::Set::SET);
  fake::chipNow = SYNCED_TIME - 100;  // the chip now reads earlier than at the set: the offset is void
  int64_t out = 0;
  ASSERT_FALSE(manualClock::now(out));
  // The state and the date agree: no chip date, so the day is the floor estimate and says so.
  EXPECT_EQ(timeState::now().state, timeState::State::Estimated);
  ASSERT_TRUE(timeState::dateEpoch(out));
  EXPECT_EQ(out, SYNCED_TIME);
}

TEST_F(TimeStateTest, ASyncIsTrustedForSixHoursWhenTheClockKeepsRunning) {
  fake::keepsClock = true;
  syncedThenWait(clockPolicy::TRUST_S - 1);
  timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, timeState::State::Trusted);
  EXPECT_EQ(info.knownNow, SYNCED_TIME + clockPolicy::TRUST_S - 1);

  fake::rawTime = SYNCED_TIME + clockPolicy::TRUST_S;
  info = timeState::now();
  EXPECT_EQ(info.state, timeState::State::Drifting);
  EXPECT_EQ(info.knownNow, SYNCED_TIME + clockPolicy::TRUST_S);
}

TEST_F(TimeStateTest, ALaterStepRenewsTheTrust) {
  fake::keepsClock = true;
  syncedThenWait(clockPolicy::TRUST_S + 60);
  ASSERT_EQ(timeState::now().state, timeState::State::Drifting);
  timeSource::recordStep(fake::rawTime, fake::rawTime + 5);
  fake::rawTime += 5;
  EXPECT_EQ(timeState::now().state, timeState::State::Trusted);
  EXPECT_EQ(timeSource::snapshot().lastSync, fake::rawTime);
}

TEST_F(TimeStateTest, WithThePolicyOffASyncStaysTrustedForTheWholePowerOn) {
  syncedThenWait(30 * 86400);
  EXPECT_EQ(timeState::now().state, timeState::State::Trusted);
}

TEST_F(TimeStateTest, ASyncHoursAgoIsDriftingNotTrustedEvenBeforeAnyStepOfTheClockIsRead) {
  fake::keepsClock = true;
  syncedThenWait(clockPolicy::TRUST_S + 1);
  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_TRUE(snap.synced);
  EXPECT_FALSE(snap.trustedAt(fake::rawTime));
  EXPECT_TRUE(snap.trustedAt(SYNCED_TIME + 1));
}

TEST_F(TimeStateTest, EveryStepSetsTheLastSyncAndALaterStepMovesIt) {
  timeSource::recordStep(400, SYNCED_TIME);
  EXPECT_EQ(timeSource::snapshot().lastSync, SYNCED_TIME);
  timeSource::recordStep(SYNCED_TIME + 50, SYNCED_TIME + 100);
  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.lastSync, SYNCED_TIME + 100);
  EXPECT_EQ(snap.step.after, SYNCED_TIME);  // the first step stays
}

TEST_F(TimeStateTest, ClassifyWithThePolicyOnTrustsASyncUnderSixHours) {
  using timeState::State;
  constexpr int64_t SYNC = 1000;
  const auto classify = [](bool sntp, bool chip, bool floor, int64_t raw, bool manual) {
    return timeState::classify(timeState::Inputs{sntp, chip, floor, raw, manual, 7777, SYNC, true});
  };
  // a: a sync under 6 hours old
  timeState::Info info = classify(true, false, true, SYNC + clockPolicy::TRUST_S - 1, false);
  EXPECT_EQ(info.state, State::Trusted);
  EXPECT_EQ(info.knownNow, SYNC + clockPolicy::TRUST_S - 1);
  info = classify(true, false, true, SYNC + clockPolicy::TRUST_S - 1, true);  // over a manual time
  EXPECT_EQ(info.state, State::Trusted);
  EXPECT_FALSE(info.manual);
  // exactly 6 hours, and a raw clock before the sync: both drift
  EXPECT_EQ(classify(true, false, true, SYNC + clockPolicy::TRUST_S, false).state, State::Drifting);
  EXPECT_EQ(classify(true, false, true, SYNC - 1, false).state, State::Drifting);
  info = classify(true, false, true, SYNC + clockPolicy::TRUST_S, false);
  EXPECT_EQ(info.knownNow, SYNC + clockPolicy::TRUST_S);
  // b: a manual time over a stale sync is estimated, even over a chip
  info = classify(true, false, true, SYNC + clockPolicy::TRUST_S, true);
  EXPECT_EQ(info.state, State::Estimated);
  EXPECT_TRUE(info.manual);
  EXPECT_EQ(info.knownNow, 7777);
  info = classify(true, true, true, SYNC + clockPolicy::TRUST_S, true);
  EXPECT_EQ(info.state, State::Estimated);
  EXPECT_TRUE(info.manual);
  info = classify(false, true, true, SYNC, true);  // no sync this power-on, manual over a chip
  EXPECT_EQ(info.state, State::Estimated);
  // c: a plausible chip date is trusted even when the sync is stale
  info = classify(true, true, true, SYNC + clockPolicy::TRUST_S, false);
  EXPECT_EQ(info.state, State::Trusted);
  EXPECT_EQ(info.knownNow, SYNC + clockPolicy::TRUST_S);
  // d: a stale sync alone drifts, whatever the floor says
  EXPECT_EQ(classify(true, false, false, SYNC + clockPolicy::TRUST_S, false).state, State::Drifting);
  // e, f: no sync this power-on
  EXPECT_EQ(classify(false, false, true, SYNC, false).state, State::Estimated);
  EXPECT_EQ(classify(false, false, false, SYNC, false).state, State::NeverSynced);
  EXPECT_EQ(classify(false, false, false, SYNC, false).knownNow, 0);
}

TEST_F(TimeStateTest, ClassifyWithThePolicyOffKeepsASyncTrustedAndAManualTimeOverAChipTrusted) {
  using timeState::State;
  timeState::Info info =
      timeState::classify(timeState::Inputs{true, false, true, 1000 + 30 * 86400, false, 0, 1000, false});
  EXPECT_EQ(info.state, State::Trusted);
  info = timeState::classify(timeState::Inputs{false, true, true, 5000, true, 7777, 1000, false});
  EXPECT_EQ(info.state, State::Trusted);
  EXPECT_TRUE(info.manual);
  info = timeState::classify(timeState::Inputs{false, false, true, 5000, true, 7777, 1000, false});
  EXPECT_EQ(info.state, State::Estimated);
}

TEST_F(TimeStateTest, ARecordOfTheOlderLayoutReadsAsNoRecord) {
  // The layout before the last sync time: magic, span, generation, trusted, hasStep, step.
  struct OldRecord {
    uint32_t magic;
    uint32_t span;
    uint32_t generation;
    uint8_t trusted;
    uint8_t hasStep;
    timeSource::Step step;
  };
  const OldRecord old{0x5453524D, 77, 3, 1, 1, {400, SYNCED_TIME}};
  static_assert(sizeof(OldRecord) <= sizeof(timeSource::Record), "the new record only grows");
  std::memset(&timeSource::detail::rtc, 0xFF, sizeof(timeSource::detail::rtc));
  std::memcpy(&timeSource::detail::rtc, &old, sizeof(old));
  fake::now = SYNCED_TIME;
  fake::rawTime = SYNCED_TIME + 10;

  timeSource::begin();

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_NE(snap.span, 77u);
  EXPECT_FALSE(snap.synced);
  EXPECT_FALSE(snap.hasStep);
  EXPECT_EQ(snap.lastSync, 0);
  EXPECT_EQ(snap.generation, 0u);
  EXPECT_NE(timeState::now().state, timeState::State::Trusted);
  EXPECT_NE(timeState::now().state, timeState::State::Drifting);
  EXPECT_EQ(timeState::now().state, timeState::State::Estimated);
}

TEST_F(TimeStateTest, ALostClockStartsANewSpanAndClearsTheRecordAndTheManualOffset) {
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(SYNCED_TIME, generation), manualClock::Set::SET);
  const uint32_t span = timeSource::snapshot().span;
  timeSource::Manual manual;
  ASSERT_TRUE(timeSource::manualOfSpan(manual));
  timeSource::recordStep(400, SYNCED_TIME + 1);

  timeSource::begin(false);
  EXPECT_EQ(timeSource::snapshot().span, span);
  EXPECT_TRUE(timeSource::snapshot().synced);
  EXPECT_EQ(timeSource::snapshot().lastSync, SYNCED_TIME + 1);
  EXPECT_TRUE(timeSource::manualOfSpan(manual));

  timeSource::begin(true);
  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.span, span + 1);
  EXPECT_FALSE(snap.synced);
  EXPECT_FALSE(snap.hasStep);
  EXPECT_EQ(snap.generation, 0u);
  EXPECT_EQ(snap.lastSync, 0);
  EXPECT_FALSE(timeSource::manualOfSpan(manual));
}

TEST(TimeStatePlausible, TheWindowIsFrom2025UpTo2100) {
  EXPECT_FALSE(timeState::plausible(1735689599LL));  // 2024-12-31 23:59:59 UTC
  EXPECT_TRUE(timeState::plausible(1735689600LL));   // 2025-01-01 00:00:00 UTC
  EXPECT_TRUE(timeState::plausible(4102444799LL));   // 2099-12-31 23:59:59 UTC
  EXPECT_FALSE(timeState::plausible(4102444800LL));  // 2100-01-01 00:00:00 UTC
}
