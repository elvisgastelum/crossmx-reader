// The SNTP step override and the RTC record behind it.
#include <Arduino.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include <ctime>

#include "TimeSource.h"

namespace {
constexpr int64_t NETWORK_TIME = 1800000000;

void sntpAnswer(const int64_t seconds) {
  timeval tv = {static_cast<time_t>(seconds), 0};
  sntp_sync_time(&tv);
}

class TimeStepTest : public ::testing::Test {
 protected:
  void SetUp() override {
    timeSource::detail::pending = timeSource::PendingRecord{};  // begin() clears it only with the policy on
    timeSource::detail::rtc = timeSource::Record{};             // a power loss
    timeSource::begin();
    fake_sntp::status = SNTP_SYNC_STATUS_RESET;
    fake_nvs::storedFloor = 0;
    fake_clock::sets = 0;
    fake_clock::lastSeconds = 0;
    fake_clock::now = -1;
    fake::keepsClock = false;
  }

  void TearDown() override {
    fake_clock::now = -1;
    fake::keepsClock = false;
  }
};
}  // namespace

TEST_F(TimeStepTest, APowerOnStartsWithNoStepAndNoTrust) {
  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 0u);
  EXPECT_FALSE(snap.synced);
  EXPECT_FALSE(snap.hasStep);
}

TEST_F(TimeStepTest, TheFirstStepRecordsTheTimeBeforeAndAfter) {
  const int64_t low = static_cast<int64_t>(time(nullptr));
  sntpAnswer(NETWORK_TIME);
  const int64_t high = static_cast<int64_t>(time(nullptr));

  EXPECT_EQ(fake_clock::sets, 1);  // the override still sets the system clock
  EXPECT_EQ(fake_clock::lastSeconds, NETWORK_TIME);

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_TRUE(snap.synced);
  EXPECT_EQ(snap.generation, 1u);
  ASSERT_TRUE(snap.hasStep);
  EXPECT_GE(snap.step.before, low);
  EXPECT_LE(snap.step.before, high);
  EXPECT_EQ(snap.step.after, NETWORK_TIME);
}

TEST_F(TimeStepTest, ALaterStepCountsButLeavesTheFirstStepRecordAlone) {
  sntpAnswer(NETWORK_TIME);
  const timeSource::Snapshot first = timeSource::snapshot();
  sntpAnswer(NETWORK_TIME + 600);

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 2u);
  EXPECT_EQ(snap.step.before, first.step.before);
  EXPECT_EQ(snap.step.after, NETWORK_TIME);
}

TEST_F(TimeStepTest, DeepSleepKeepsTheRecordAndASecondStepContinuesTheGeneration) {
  sntpAnswer(NETWORK_TIME);
  timeSource::begin();  // a deep-sleep wake: the magic word is still there

  timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 1u);
  EXPECT_TRUE(snap.synced);
  EXPECT_TRUE(snap.hasStep);

  sntpAnswer(NETWORK_TIME + 3600);  // a later wake, interrupted by a second step
  snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 2u);  // not restarted at 0
  EXPECT_EQ(snap.step.after, NETWORK_TIME);
}

TEST_F(TimeStepTest, APowerLossClearsTheRecord) {
  sntpAnswer(NETWORK_TIME);
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 0u);
  EXPECT_FALSE(snap.synced);
  EXPECT_FALSE(snap.hasStep);
}

TEST_F(TimeStepTest, TheStepStillWritesTheFloorAndMarksTheSyncCompletedOnce) {
  sntpAnswer(NETWORK_TIME);
  EXPECT_GT(fake_nvs::storedFloor, 0);  // trustedtime::note() ran although the sync callback is bypassed
  EXPECT_EQ(sntp_get_sync_status(), SNTP_SYNC_STATUS_COMPLETED);
  EXPECT_EQ(sntp_get_sync_status(), SNTP_SYNC_STATUS_RESET);
}

TEST_F(TimeStepTest, TheBootFloorRestoreIsNotAStep) {
  fake_nvs::storedFloor = static_cast<int64_t>(time(nullptr)) + 1000;  // a floor ahead of the clock
  trustedtime::init();
  EXPECT_EQ(fake_clock::sets, 1);  // the clock was restored to the floor, yet no step is recorded

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 0u);
  EXPECT_FALSE(snap.synced);
  EXPECT_FALSE(snap.hasStep);
}

namespace {
bool steppingWhenTheClockMoved = false;
bool hasStepWhenTheClockMoved = true;
void observeClockSet() {
  const timeSource::Snapshot snap = timeSource::snapshot();
  steppingWhenTheClockMoved = snap.stepping;
  hasStepWhenTheClockMoved = snap.hasStep;
}
}  // namespace

TEST_F(TimeStepTest, TheStepIsMarkedUnderWayBeforeTheClockMovesAndClearedWhenRecorded) {
  EXPECT_FALSE(timeSource::snapshot().stepping);
  fake_clock::onSet = observeClockSet;
  sntpAnswer(NETWORK_TIME);
  fake_clock::onSet = nullptr;

  EXPECT_TRUE(steppingWhenTheClockMoved);
  EXPECT_FALSE(hasStepWhenTheClockMoved);  // the record was not written yet: that is the window
  EXPECT_FALSE(timeSource::snapshot().stepping);
  EXPECT_TRUE(timeSource::snapshot().hasStep);
}

TEST_F(TimeStepTest, ALostClockRestoredByInitStartsANewSpanWithNoTrust) {
  sntpAnswer(NETWORK_TIME);
  const uint32_t span = timeSource::snapshot().span;
  ASSERT_TRUE(timeSource::snapshot().synced);

  fake_clock::now = 5;  // the battery was cut: the clock counts from near 0
  fake_nvs::storedFloor = NETWORK_TIME;
  const bool lost = trustedtime::init(true);
  EXPECT_TRUE(lost);
  timeSource::begin(lost);

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_NE(snap.span, span);
  EXPECT_FALSE(snap.synced);
  EXPECT_FALSE(snap.hasStep);
  EXPECT_EQ(snap.lastSync, 0);
  EXPECT_EQ(snap.generation, 0u);
}

TEST_F(TimeStepTest, AKeptClockLeavesTheSpanTheRecordAndTheTrust) {
  sntpAnswer(NETWORK_TIME);
  const timeSource::Snapshot before = timeSource::snapshot();

  fake_clock::now = NETWORK_TIME + 3600;  // the clock ran on through the sleep
  fake_nvs::storedFloor = NETWORK_TIME;
  const bool lost = trustedtime::init(true);
  EXPECT_FALSE(lost);
  timeSource::begin(lost);

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.span, before.span);
  EXPECT_TRUE(snap.synced);
  EXPECT_TRUE(snap.hasStep);
  EXPECT_EQ(snap.generation, before.generation);
  EXPECT_EQ(snap.lastSync, NETWORK_TIME);
}

TEST_F(TimeStepTest, WithThePolicyOnTheRealStepOverrideQueuesEachCorrection) {
  fake::keepsClock = true;
  sntpAnswer(NETWORK_TIME);
  const timeSource::Snapshot first = timeSource::snapshot();
  sntpAnswer(NETWORK_TIME + 3600);

  timeSource::Correction items[timeSource::MAX_PENDING];
  ASSERT_EQ(timeSource::pendingCorrections(items), 2u);
  EXPECT_EQ(items[0].span, first.span);
  EXPECT_EQ(items[0].generation, 0u);
  EXPECT_EQ(items[0].previousSync, 0);  // the first step of the power-on
  EXPECT_EQ(items[0].before, first.step.before);
  EXPECT_EQ(items[0].after, NETWORK_TIME);
  EXPECT_EQ(items[1].span, first.span);
  EXPECT_EQ(items[1].generation, 1u);
  EXPECT_EQ(items[1].previousSync, NETWORK_TIME);
  EXPECT_EQ(items[1].after, NETWORK_TIME + 3600);
}

TEST_F(TimeStepTest, WithThePolicyOffTheRealStepOverrideQueuesNothing) {
  sntpAnswer(NETWORK_TIME);
  timeSource::Correction items[timeSource::MAX_PENDING];
  EXPECT_EQ(timeSource::pendingCorrections(items), 0u);
}
