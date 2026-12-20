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
    timeSource::detail::rtc = timeSource::Record{};  // a power loss
    timeSource::begin();
    fake_sntp::status = SNTP_SYNC_STATUS_RESET;
    fake_nvs::storedFloor = 0;
    fake_clock::sets = 0;
    fake_clock::lastSeconds = 0;
  }
};
}  // namespace

TEST_F(TimeStepTest, APowerOnStartsWithNoStepAndNoTrust) {
  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_EQ(snap.generation, 0u);
  EXPECT_FALSE(snap.trusted);
  EXPECT_FALSE(snap.hasStep);
}

TEST_F(TimeStepTest, TheFirstStepRecordsTheTimeBeforeAndAfter) {
  const int64_t low = static_cast<int64_t>(time(nullptr));
  sntpAnswer(NETWORK_TIME);
  const int64_t high = static_cast<int64_t>(time(nullptr));

  EXPECT_EQ(fake_clock::sets, 1);  // the override still sets the system clock
  EXPECT_EQ(fake_clock::lastSeconds, NETWORK_TIME);

  const timeSource::Snapshot snap = timeSource::snapshot();
  EXPECT_TRUE(snap.trusted);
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
  EXPECT_TRUE(snap.trusted);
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
  EXPECT_FALSE(snap.trusted);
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
  EXPECT_FALSE(snap.trusted);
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
