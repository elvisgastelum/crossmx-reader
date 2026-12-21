// The manual clock offset: where it lives (RTC or NVS), when it is void, and what reads it.
#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <vector>

#include "LocalStats.h"
#include "StatsMath.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/time/ClockPolicy.h"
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
    timeSource::detail::pending = timeSource::PendingRecord{};  // begin() clears it only with the policy on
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
    timeSource::recordStep(0, 0);  // ends a step an earlier test left under way; the power loss clears the rest
    fake::keepsClock = false;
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

  // The SNTP override records a step: the system clock moves from `before` to `after`.
  static void step(int64_t before, int64_t after) {
    fake::rawTime = before;
    timeSource::beginStep();
    fake::now = after;
    fake::rawTime = after;
    timeSource::recordStep(before, after);
  }

  void TearDown() override { fake::keepsClock = false; }

  static manualClock::CheckResult lastCheck() {
    manualClock::CheckResult result{};
    EXPECT_TRUE(manualClock::lastCheck(result));
    return result;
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

TEST_F(ManualClockTest, BeginLoadsTheRecordSoLaterReadsNeedNoNvs) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  manualClock::detail::reset();
  manualClock::begin();
  fake_nvs::opens = false;
  int64_t now;
  EXPECT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC + 3 * HOUR);
}

TEST_F(ManualClockTest, AChipSetBackStopsTheNvsOffsetButKeepsTheRecordForTheCheck) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  fake::chipNow = JAN_15_2027_0800_UTC - 10;
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::poll();  // a poll no longer removes it
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  EXPECT_TRUE(manualClock::checkPending());
}

TEST_F(ManualClockTest, AStepAfterTheSetStopsTheNvsOffsetButTheRecordWaitsForTheCheck) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::poll();
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  EXPECT_TRUE(manualClock::checkPending());
}

TEST_F(ManualClockTest, APowerLossAfterAStepKeepsThePendingNvsRecord) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  manualClock::poll();
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));

  cutPower();  // a new span that SNTP has not set: the offset applies again until the check
  int64_t now;
  EXPECT_TRUE(manualClock::now(now));
  EXPECT_TRUE(manualClock::checkPending());
}

TEST_F(ManualClockTest, AReadNeverWritesNvs) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  const std::vector<uint8_t> before = fake_nvs::keyed()["rec"];
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  int64_t now;
  int64_t offset;
  uint32_t generation;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(manualClock::rawOffset(offset, generation));
  EXPECT_EQ(fake_nvs::keyed()["rec"], before);
}

TEST_F(ManualClockTest, APollKeepsAValidNvsOffset) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  manualClock::poll();
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  int64_t now;
  EXPECT_TRUE(manualClock::now(now));
}

TEST_F(ManualClockTest, ANetworkStepAfterAPowerLossStopsTheNvsOffsetButKeepsTheRecord) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  cutPower();
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 2);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::poll();
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  EXPECT_TRUE(manualClock::checkPending());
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

// X4 board: the manual clock lives in RTC memory and is checked at the first step of the span.
TEST_F(ManualClockTest, X4DriftJustUnderTheToleranceIsAccepted) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);  // offset = JAN_15 - 400
  step(500, JAN_15_2027_0800_UTC + 100 + 599);
  ASSERT_TRUE(manualClock::checkPending());
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(due.diff, 599);
  EXPECT_EQ(due.networkNow, JAN_15_2027_0800_UTC + 100 + 599);
}

TEST_F(ManualClockTest, X4DriftOfExactlyTheToleranceIsAccepted) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  step(500, JAN_15_2027_0800_UTC + 100 - 600);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(due.diff, -600);
}

TEST_F(ManualClockTest, X4DriftJustOverTheToleranceIsCorrected) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  step(500, JAN_15_2027_0800_UTC + 100 + 601);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::CORRECTED);
  EXPECT_EQ(due.diff, 601);
}

TEST_F(ManualClockTest, X4FinishCheckClearsTheOffsetAndStoresTheResult) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  step(500, JAN_15_2027_0800_UTC + 100 + 601);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);

  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(timeState::now().manual);
  EXPECT_FALSE(manualClock::checkPending());
  const manualClock::CheckResult result = lastCheck();
  EXPECT_EQ(result.outcome, manualClock::Outcome::CORRECTED);
  EXPECT_EQ(result.offsetGeneration, due.offsetGeneration);
  EXPECT_EQ(result.diff, 601);
  EXPECT_EQ(result.at, JAN_15_2027_0800_UTC + 100 + 601);
  manualClock::Due again{};
  EXPECT_FALSE(manualClock::checkDue(again));
}

TEST_F(ManualClockTest, AnAcceptedCheckStoresItsResultToo) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  step(500, JAN_15_2027_0800_UTC + 100 + 599);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  const manualClock::CheckResult result = lastCheck();
  EXPECT_EQ(result.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(result.diff, 599);
}

TEST_F(ManualClockTest, TheResultIsPendingRightAfterTheSet) {
  manualClock::CheckResult result{};
  EXPECT_FALSE(manualClock::lastCheck(result));
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(JAN_15_2027_0800_UTC, generation), Set::SET);
  result = lastCheck();
  EXPECT_EQ(result.outcome, manualClock::Outcome::PENDING);
  EXPECT_EQ(result.offsetGeneration, generation);
  EXPECT_EQ(result.diff, 0);
  EXPECT_EQ(result.at, 0);
  EXPECT_TRUE(fake_nvs::keyed().count("res"));
}

TEST_F(ManualClockTest, NothingIsDueBeforeNetworkTime) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  manualClock::Due due{};
  EXPECT_FALSE(manualClock::checkDue(due));
  EXPECT_TRUE(manualClock::checkPending());
}

TEST_F(ManualClockTest, NothingIsDueMidStep) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  step(500, JAN_15_2027_0800_UTC + 100);
  timeSource::beginStep();
  manualClock::Due due{};
  EXPECT_FALSE(manualClock::checkDue(due));
}

TEST_F(ManualClockTest, ALostX4SettingIsStoredUnchecked) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  cutPower();
  step(400, JAN_15_2027_0800_UTC + 5);
  manualClock::Due due{};
  EXPECT_FALSE(manualClock::checkDue(due));
  EXPECT_FALSE(manualClock::checkPending());
  manualClock::poll();
  const manualClock::CheckResult result = lastCheck();
  EXPECT_EQ(result.outcome, manualClock::Outcome::UNCHECKED);
  EXPECT_EQ(result.at, JAN_15_2027_0800_UTC + 5);
}

TEST_F(ManualClockTest, APollBeforeNetworkTimeLeavesThePendingResult) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  cutPower();
  manualClock::poll();
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::PENDING);
}

TEST_F(ManualClockTest, APollNeverOverwritesAFinishedResult) {
  ASSERT_EQ(store(JAN_15_2027_0800_UTC), Set::SET);
  step(500, JAN_15_2027_0800_UTC + 100);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  manualClock::poll();
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::ACCEPTED);
}

// Chip board: the record is in NVS and survives power losses until the check.
TEST_F(ManualClockTest, AChipBoardRecordStaysPendingAcrossAPowerLossAndIsCheckedAgainstTheChip) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  cutPower();
  fake::chipNow = JAN_15_2027_0800_UTC + 50;
  step(400, JAN_15_2027_0800_UTC + 3 * HOUR + 50 + 599);
  ASSERT_TRUE(manualClock::checkPending());
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(due.diff, 599);
  EXPECT_EQ(due.networkNow, JAN_15_2027_0800_UTC + 3 * HOUR + 50 + 599);
}

TEST_F(ManualClockTest, AChipBoardDriftOverTheToleranceIsCorrected) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  step(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 3 * HOUR - 601);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::CORRECTED);
  EXPECT_EQ(due.diff, -601);
}

TEST_F(ManualClockTest, AChipBoardFinishCheckLeavesTheChipWriteDueAndTheOffsetUnapplied) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  cutPower();
  step(400, JAN_15_2027_0800_UTC + 3 * HOUR + 10);
  EXPECT_FALSE(manualClock::chipWriteDue());
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);

  int64_t now;
  int64_t offset;
  uint32_t generation;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(manualClock::rawOffset(offset, generation));
  EXPECT_FALSE(manualClock::checkPending());
  EXPECT_TRUE(manualClock::chipWriteDue());
  EXPECT_TRUE(fake_nvs::keyed().count("rec"));
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::ACCEPTED);

  manualClock::detail::reset();  // a reboot reads the phase back
  EXPECT_TRUE(manualClock::chipWriteDue());
  EXPECT_FALSE(manualClock::now(now));

  manualClock::chipWritten();
  EXPECT_FALSE(manualClock::chipWriteDue());
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
}

TEST_F(ManualClockTest, AChipSetBackBeforeTheCheckIsUnchecked) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  fake::chipNow = JAN_15_2027_0800_UTC - 10;
  step(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 20);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::UNCHECKED);
  EXPECT_EQ(due.diff, 0);
  manualClock::finishCheck(due);
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::UNCHECKED);
  EXPECT_TRUE(manualClock::chipWriteDue());
}

TEST_F(ManualClockTest, AnOldNvsRecordWithPhaseByteZeroReadsActive) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  std::vector<uint8_t>& raw = fake_nvs::keyed()["rec"];
  ASSERT_EQ(raw.size(), 32u);
  raw[1] = 0;  // the byte T17 wrote as padding
  manualClock::detail::reset();
  int64_t now;
  ASSERT_TRUE(manualClock::now(now));
  EXPECT_EQ(now, JAN_15_2027_0800_UTC + 3 * HOUR);
  EXPECT_TRUE(manualClock::checkPending());
  EXPECT_FALSE(manualClock::chipWriteDue());
}

TEST_F(ManualClockTest, AnNvsWriteFailureInFinishCheckKeepsTheCheckPendingAndALaterOneMarksItChecked) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  step(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 3 * HOUR + 10);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));

  fake_nvs::writes = false;
  manualClock::finishCheck(due);
  fake_nvs::writes = true;
  EXPECT_FALSE(manualClock::chipWriteDue());
  EXPECT_TRUE(manualClock::checkPending());

  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  EXPECT_TRUE(manualClock::chipWriteDue());
  EXPECT_FALSE(manualClock::checkPending());
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::ACCEPTED);
}

TEST_F(ManualClockTest, TheChipMayBeSyncedWhenNoManualRecordExists) {
  chipBoard(JAN_15_2027_0800_UTC);
  EXPECT_TRUE(manualClock::chipSyncAllowed());
}

TEST_F(ManualClockTest, TheChipIsOffLimitsFromTheSetUntilChipWrittenAndNeverWrittenByTheQuery) {
  chipBoard(JAN_15_2027_0800_UTC);
  ASSERT_EQ(store(JAN_15_2027_0800_UTC + 3 * HOUR), Set::SET);
  EXPECT_FALSE(manualClock::chipSyncAllowed());  // ACTIVE: the check is pending

  // A rewrite of the chip now would move the reference of the check: the diff would be off by the chip jump.
  fake::chipNow += 5 * HOUR;
  step(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 3 * HOUR + 10);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_NE(due.outcome, manualClock::Outcome::ACCEPTED);  // the moved chip makes the check wrong
  EXPECT_FALSE(manualClock::chipSyncAllowed());

  fake::chipNow -= 5 * HOUR;  // the chip as it was at the set
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  ASSERT_TRUE(manualClock::chipWriteDue());
  EXPECT_FALSE(manualClock::chipSyncAllowed());  // CHECKED: chipRepair owns the chip write

  manualClock::chipWritten();
  EXPECT_TRUE(manualClock::chipSyncAllowed());
}

// The clock keeps running in sleep (clockPolicy::keepsClock): a sync is trusted for clockPolicy::TRUST_S only.
TEST_F(ManualClockTest, WithThePolicyOnASetIsRefusedUnderSixHoursAfterASyncAndAcceptedOverIt) {
  fake::keepsClock = true;
  step(500, JAN_15_2027_0800_UTC);
  fake::rawTime = JAN_15_2027_0800_UTC + 5 * HOUR + 59 * 60;
  EXPECT_EQ(store(JAN_15_2027_0800_UTC), Set::REJECTED);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));

  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(later + 1200, generation), Set::SET);

  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, State::Estimated);
  EXPECT_TRUE(info.manual);
  EXPECT_EQ(info.knownNow, later + 1200);
  timeSource::Manual manual;
  ASSERT_TRUE(timeSource::manualOfSpan(manual));
  EXPECT_EQ(manual.stepGeneration, timeSource::snapshot().generation);
}

TEST_F(ManualClockTest, WithThePolicyOnASetAfterASyncIsCheckedOnlyAgainstANewStep) {
  fake::keepsClock = true;
  step(500, JAN_15_2027_0800_UTC);
  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  ASSERT_EQ(store(later + 1200), Set::SET);

  manualClock::Due due{};
  EXPECT_TRUE(manualClock::checkPending());
  EXPECT_FALSE(manualClock::checkDue(due));  // the only step so far came before the set

  // The step 30 s after the set finds the manual clock 1200 s ahead: network time minus (before + offset) = -1170.
  step(later, later + 30);
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::CORRECTED);
  EXPECT_EQ(due.diff, -1170);
  EXPECT_EQ(due.networkNow, later + 30);

  manualClock::finishCheck(due);
  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(manualClock::checkPending());
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::CORRECTED);
  EXPECT_EQ(timeState::now().state, State::Trusted);
}

TEST_F(ManualClockTest, WithThePolicyOnASetThatIsCloseToTheNextStepIsAccepted) {
  fake::keepsClock = true;
  step(500, JAN_15_2027_0800_UTC);
  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  ASSERT_EQ(store(later + 1200), Set::SET);

  step(later, later + 1200 + 300);  // 300 s off the manual clock
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(due.diff, 300);

  manualClock::finishCheck(due);
  EXPECT_FALSE(manualClock::checkPending());
  EXPECT_EQ(lastCheck().outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(lastCheck().diff, 300);
}

TEST_F(ManualClockTest, WithThePolicyOnTheCheckUsesTheStepRightAfterTheSetEvenAfterADeepSleepAndAnotherStep) {
  fake::keepsClock = true;
  step(500, JAN_15_2027_0800_UTC);
  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  ASSERT_EQ(store(later + 1200), Set::SET);

  step(later, later + 1200 + 300);                // the step that follows the set
  timeSource::begin();                            // a deep-sleep wake keeps the records
  step(later + 5 * HOUR, later + 5 * HOUR + 40);  // a later step must not replace it
  ASSERT_EQ(timeSource::snapshot().generation, 3u);

  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(due.diff, 300);
}

TEST_F(ManualClockTest, WithThePolicyOnTheCheckAwaitsAStepUntilOneLandsAfterTheSet) {
  fake::keepsClock = true;
  EXPECT_FALSE(manualClock::checkAwaitsStep());  // nothing is pending
  EXPECT_FALSE(manualClock::checkPending());

  step(500, JAN_15_2027_0800_UTC);
  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  ASSERT_EQ(store(later + 1200), Set::SET);
  EXPECT_TRUE(manualClock::checkPending());
  EXPECT_TRUE(manualClock::checkAwaitsStep());

  step(later, later + 1500);
  EXPECT_TRUE(manualClock::checkPending());  // the check has not run yet
  EXPECT_FALSE(manualClock::checkAwaitsStep());
}

TEST_F(ManualClockTest, WithThePolicyOnALostManualStepRecordLeavesTheCheckUnchecked) {
  fake::keepsClock = true;
  step(500, JAN_15_2027_0800_UTC);
  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  ASSERT_EQ(store(later + 1200), Set::SET);
  step(later, later + 1500);
  timeSource::detail::manualStep = timeSource::ManualStepRecord{};  // the record of that step is gone

  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::UNCHECKED);
  EXPECT_EQ(due.diff, 0);
}

TEST_F(ManualClockTest, WithThePolicyOnAChipBoardAcceptsASetOnceTheSyncIsStaleAndChecksItAfterANewStep) {
  fake::keepsClock = true;
  chipBoard(JAN_15_2027_0800_UTC);
  step(JAN_15_2027_0800_UTC - 100, JAN_15_2027_0800_UTC);
  const int64_t later = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  fake::rawTime = later;
  fake::now = later;
  fake::chipNow = static_cast<time_t>(later);
  ASSERT_FALSE(timeSource::snapshot().trustedAt(later));  // the chip makes the state Trusted; the sync is stale
  ASSERT_EQ(store(later + 3 * HOUR), Set::SET);

  const timeState::Info info = timeState::now();
  EXPECT_EQ(info.state, State::Estimated);  // a manual time over a chip is not trusted while the policy is on
  EXPECT_TRUE(info.manual);
  manualClock::Due due{};
  EXPECT_TRUE(manualClock::checkPending());
  EXPECT_FALSE(manualClock::checkDue(due));  // no step since the set

  fake::chipNow = static_cast<time_t>(later + 100);
  step(later, later + 3 * HOUR + 20);
  ASSERT_TRUE(manualClock::checkDue(due));
  EXPECT_EQ(due.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(due.diff, -80);  // against the chip after the step: network time minus (chip + offset)
}

TEST_F(ManualClockTest, WithThePolicyOffASetIsStillRefusedLongAfterASync) {
  step(500, JAN_15_2027_0800_UTC);
  fake::rawTime = JAN_15_2027_0800_UTC + 6 * HOUR + 60;
  EXPECT_EQ(store(JAN_15_2027_0800_UTC), Set::REJECTED);
}
