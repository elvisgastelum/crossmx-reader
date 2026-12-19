// The manual clock offset: where it lives (RTC or NVS), when it is void, and what reads it.
#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstdlib>

#include "LocalStats.h"
#include "StatsMath.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {
constexpr int64_t JAN_15_2027_0800_UTC = 1800000000;
constexpr int64_t HOUR = 3600;

using manualClock::Set;
using timeState::State;

void powerLoss() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
}

class ManualClockTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_nvs::clearKeyed();
    fake_random::next = 0xABCD1234;
    fake::now = 0;
    fake::rawTime = 400;  // never synced: time() counts from near 0
    fake::noteCalls = 0;
    fake::chipNow = 0;
    fake::chipPresent = false;
    fake::chipDisplayCalls = 0;
    setenv("TZ", "UTC0", 1);
    tzset();
    powerLoss();
    manualClock::detail::reset();
  }

  static Set store(int64_t utc) {
    uint32_t generation = 0;
    return manualClock::store(utc, generation);
  }

  // A chip board whose chip holds a plausible date.
  static void chipBoard(int64_t chip) {
    fake::chipPresent = true;
    fake::chipNow = static_cast<time_t>(chip);
    fake::now = chip;
    fake::rawTime = chip;
  }

  // The power cut: the RTC records go, NVS stays, the RAM copy of the NVS record is gone.
  static void cutPower() {
    powerLoss();
    manualClock::detail::reset();
  }
};
}  // namespace

TEST_F(ManualClockTest, NeverSyncedX4ReportsAKnownTimeAfterAManualSet) {
  ASSERT_EQ(timeState::now().state, State::NeverSynced);
  EXPECT_FALSE(clockDisplay::shown());

  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  fake::rawTime += 90;

  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, State::Estimated);
  EXPECT_TRUE(info.manual);
  EXPECT_EQ(info.knownNow, JAN_15_2027_0800_UTC + 90);
  EXPECT_TRUE(clockDisplay::shown());
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "08:01");

  const int32_t day = StatsMath::localDay(JAN_15_2027_0800_UTC, StatsMath::utcOffsetMinutesAt(JAN_15_2027_0800_UTC));
  EXPECT_EQ(StatsMath::today(info.knownNow), day);
  const localStats::Today today = localStats::today();
  EXPECT_EQ(today.state, State::Estimated);
  EXPECT_EQ(today.day, day);
}

TEST_F(ManualClockTest, ASetOutsideThePlausibleWindowIsRejected) {
  EXPECT_EQ(store(1735689599), Set::REJECTED);
  EXPECT_EQ(store(4102444800), Set::REJECTED);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_EQ(timeState::now().state, State::NeverSynced);
}

TEST_F(ManualClockTest, TheFloorAndTheSystemClockStayWhereTheyWereAhead) {
  fake::now = JAN_15_2027_0800_UTC;
  fake::rawTime = JAN_15_2027_0800_UTC;
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 30 * 86400), Set::SET);
  EXPECT_EQ(fake::now, JAN_15_2027_0800_UTC);
  EXPECT_EQ(fake::noteCalls, 0);
  EXPECT_EQ(fake::rawTime, JAN_15_2027_0800_UTC);
  EXPECT_EQ(trustedtime::trustedNow(), JAN_15_2027_0800_UTC);
}

TEST_F(ManualClockTest, TheFloorAndTheSystemClockStayWhereTheyWereBehind) {
  fake::now = JAN_15_2027_0800_UTC;
  fake::rawTime = JAN_15_2027_0800_UTC;
  ASSERT_EQ(store(JAN_15_2027_0800_UTC - 30 * 86400), Set::SET);
  EXPECT_EQ(fake::now, JAN_15_2027_0800_UTC);
  EXPECT_EQ(fake::noteCalls, 0);
  EXPECT_EQ(fake::rawTime, JAN_15_2027_0800_UTC);
  int64_t now;
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC - 30 * 86400);
}

TEST_F(ManualClockTest, ASetThenAStepKeepsOnlyTheStepAndVoidsTheOffset) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  fake::rawTime = 500;
  timeSource::recordStep(500, JAN_15_2027_0800_UTC + 7);
  fake::rawTime = JAN_15_2027_0800_UTC + 7;

  const timeSource::Snapshot snapshot = timeSource::snapshot();
  ASSERT_TRUE(snapshot.hasStep);
  EXPECT_EQ(snapshot.step.before, 500);
  EXPECT_EQ(snapshot.step.after, JAN_15_2027_0800_UTC + 7);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(timeState::now().manual);
  EXPECT_EQ(store(JAN_15_2027_0800_UTC), Set::REJECTED);
}

TEST_F(ManualClockTest, ASetIsRejectedWhileAStepIsUnderWay) {
  timeSource::beginStep();
  EXPECT_EQ(store(JAN_15_2027_0800_UTC), Set::REJECTED);
}

TEST_F(ManualClockTest, TheRtcOffsetIsLostOnPowerLoss) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  cutPower();
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_EQ(timeState::now().state, State::NeverSynced);
}

TEST_F(ManualClockTest, AChipWithNoReadingUsesTheRtcOffset) {
  fake::chipPresent = true;  // fake::chipNow stays 0: the chip answers nothing
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
  int64_t now;
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC);
  cutPower();
  EXPECT_FALSE(manualClock::now(now));
}

TEST_F(ManualClockTest, RawOffsetIsTheManualTimeMinusTheSystemClock) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  int64_t offset = 0;
  uint32_t generation = 0;
  ASSERT_TRUE(manualClock::rawOffset(offset, generation));
  EXPECT_EQ(offset, JAN_15_2027_0800_UTC - 400);
  EXPECT_NE(generation, 0u);
}

TEST_F(ManualClockTest, AChipBoardStoresTheOffsetInNvsAgainstTheChip) {
  chipBoard(JAN_15_2027_0800_UTC);
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(JAN_15_2027_0800_UTC + 3 * HOUR, generation), Set::SET);
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));

  fake::chipNow += 50;
  int64_t now;
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC + 3 * HOUR + 50);
  uint32_t rawGeneration = 0;
  int64_t offset = 0;
  ASSERT_TRUE(manualClock::rawOffset(offset, rawGeneration));
  EXPECT_EQ(rawGeneration, generation);
  EXPECT_EQ(offset, now - timeState::rawTime());
}

TEST_F(ManualClockTest, TheNvsOffsetSurvivesAPowerLossAndAReload) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  cutPower();
  int64_t now;
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC + 3 * HOUR);

  manualClock::detail::reset();  // a reboot: the record is read from NVS again
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC + 3 * HOUR);
}

TEST_F(ManualClockTest, AChipSetBackVoidsTheNvsOffsetForGood) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  fake::chipNow = JAN_15_2027_0800_UTC - 10;
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::poll();  // a read that found the record void asks the poll to remove it
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));

  fake::chipNow = JAN_15_2027_0800_UTC + 500;  // moving forward again does not bring it back
  EXPECT_FALSE(manualClock::now(now));
  manualClock::detail::reset();
  EXPECT_FALSE(manualClock::now(now));
}

TEST_F(ManualClockTest, AStepAfterTheSetVoidsTheNvsOffset) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::poll();
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
}

TEST_F(ManualClockTest, AStepVoidsTheNvsOffsetWithoutAnyReadAndAPowerLossDoesNotBringItBack) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  manualClock::poll();  // no read in between
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));

  cutPower();
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
}

TEST_F(ManualClockTest, AReadNeverWritesNvsSoAVoidRecordWaitsForThePoll) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  int64_t now;
  int64_t offset;
  uint32_t generation;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(manualClock::rawOffset(offset, generation));
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  manualClock::poll();
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
}

TEST_F(ManualClockTest, APollKeepsAValidNvsOffset) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  manualClock::poll();
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  int64_t now;
  EXPECT_TRUE(manualClock::now(now));
}

TEST_F(ManualClockTest, ANetworkStepAfterAPowerLossVoidsTheNvsOffset) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  cutPower();
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::poll();
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
}

TEST_F(ManualClockTest, ANvsWriteFailureStoresNothing) {
  chipBoard(JAN_15_2027_0800_UTC);
  fake_nvs::writes = false;
  EXPECT_EQ(store(JAN_15_2027_0800_UTC + HOUR), Set::FAILED);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
}

TEST_F(ManualClockTest, ARtcSetDropsAnOlderNvsRecord) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + HOUR), Set::SET);
  ASSERT_TRUE(fake_nvs::keyed().count("rec"));

  fake::chipNow = 0;  // the chip lost its reading
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 2 * HOUR), Set::SET);
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
  int64_t now;
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC + 2 * HOUR);
}

TEST_F(ManualClockTest, AChipBoardClockShowsTheManualTime) {
  chipBoard(JAN_15_2027_0800_UTC);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "CHIP");

  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "11:00");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "11:00 AM");
  struct tm local{};
  ASSERT_TRUE(clockDisplay::localTime(local));
  EXPECT_EQ(local.tm_hour, 11);
}

TEST_F(ManualClockTest, AChipBoardTodayFollowsTheManualDay) {
  chipBoard(JAN_15_2027_0800_UTC);
  const int32_t chipDay = StatsMath::today(JAN_15_2027_0800_UTC);
  EXPECT_EQ(localStats::today().day, chipDay);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 2 * 86400), Set::SET);
  EXPECT_EQ(localStats::today().day, chipDay + 2);
}
