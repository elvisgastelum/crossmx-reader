// The power-on span id and the time-state API.
#include <HalClock.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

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
    powerLoss();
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
  EXPECT_FALSE(timeSource::snapshot().trusted);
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

TEST(TimeStatePlausible, TheWindowIsFrom2025UpTo2100) {
  EXPECT_FALSE(timeState::plausible(1735689599LL));  // 2024-12-31 23:59:59 UTC
  EXPECT_TRUE(timeState::plausible(1735689600LL));   // 2025-01-01 00:00:00 UTC
  EXPECT_TRUE(timeState::plausible(4102444799LL));   // 2099-12-31 23:59:59 UTC
  EXPECT_FALSE(timeState::plausible(4102444800LL));  // 2100-01-01 00:00:00 UTC
}
