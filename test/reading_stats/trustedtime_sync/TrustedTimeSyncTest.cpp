// syncNow() against the real lib/TrustedTime/TrustedTime.cpp with a host SNTP stub that
// reports COMPLETED once, like the pinned ESP-IDF.
#include <Arduino.h>
#include <Preferences.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include "lib/TrustedTime/TrustedTime.h"

namespace {
class TrustedTimeSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_sntp::status = SNTP_SYNC_STATUS_RESET;
    fake_sntp::completeAt = ~0UL;
    fake_sntp::reads = 0;
    fake_arduino::ticks = 0;
    fake_arduino::configurations = 0;
    fake_nvs::storedFloor = 0;
    fake_clock::now = -1;
    fake_clock::sets = 0;
  }

  void TearDown() override { fake_clock::now = -1; }

  static void setClock(const int64_t seconds) {
    const timeval tv = {static_cast<time_t>(seconds), 0};
    settimeofday(&tv, nullptr);
  }
};

constexpr int64_t FLOOR = 1900000000;
}  // namespace

TEST_F(TrustedTimeSyncTest, ReportsTrueWhenTheSyncCompletesDuringTheWait) {
  fake_sntp::completeAt = 300;
  EXPECT_TRUE(trustedtime::syncNow(5000));
  EXPECT_EQ(fake_arduino::configurations, 1);
  EXPECT_GE(fake_arduino::ticks, 300u);
  EXPECT_LT(fake_arduino::ticks, 5000u);
}

TEST_F(TrustedTimeSyncTest, ReadsTheStatusOncePerPassAndKeepsTheResult) {
  fake_sntp::completeAt = 300;
  EXPECT_TRUE(trustedtime::syncNow(5000));
  // Passes at 0, 100, 200 and 300 ms; no extra read after the loop.
  EXPECT_EQ(fake_sntp::reads, 4);
}

TEST_F(TrustedTimeSyncTest, ReportsTrueWhenTheSyncAlreadyCompleted) {
  fake_sntp::status = SNTP_SYNC_STATUS_COMPLETED;
  EXPECT_TRUE(trustedtime::syncNow(5000));
  EXPECT_EQ(fake_arduino::ticks, 0u);
  EXPECT_EQ(fake_sntp::reads, 1);
}

TEST_F(TrustedTimeSyncTest, ReportsFalseOnTimeoutAndLeavesTheFloor) {
  EXPECT_FALSE(trustedtime::syncNow(500));
  EXPECT_GE(fake_arduino::ticks, 500u);
  EXPECT_EQ(fake_nvs::storedFloor, 0);
}

TEST_F(TrustedTimeSyncTest, CatchesACompletionInTheLastSliceBeforeTheDeadline) {
  fake_sntp::completeAt = 500;
  EXPECT_TRUE(trustedtime::syncNow(500));
  // Passes at 0, 100, 200, 300, 400 and 500 ms; no extra read after the loop.
  EXPECT_EQ(fake_sntp::reads, 6);
}

TEST_F(TrustedTimeSyncTest, ReportsFalseWhenTheSyncCompletesAfterTheDeadline) {
  fake_sntp::completeAt = 1000;
  EXPECT_FALSE(trustedtime::syncNow(500));
}

TEST_F(TrustedTimeSyncTest, PersistsTheFloorAfterASuccessfulSync) {
  fake_sntp::completeAt = 100;
  ASSERT_TRUE(trustedtime::syncNow(5000));
  // The host clock is a plausible date, so note() wrote it to the NVS stand-in.
  EXPECT_GT(fake_nvs::storedFloor, 0);
}

TEST_F(TrustedTimeSyncTest, AClockThatRanFastAndWasSetBackIsNotRaisedAgainWhenItKeepsRunning) {
  fake_clock::now = FLOOR + 5000;  // the clock ran fast
  trustedtime::note();             // the floor follows it
  ASSERT_EQ(fake_nvs::storedFloor, FLOOR + 5000);
  setClock(FLOOR);  // an SNTP step set it back
  fake_clock::sets = 0;

  EXPECT_FALSE(trustedtime::init(true));
  EXPECT_EQ(fake_clock::now, FLOOR);
  EXPECT_EQ(fake_clock::sets, 0);

  EXPECT_FALSE(trustedtime::init());  // without the option the floor wins, as before
  EXPECT_EQ(fake_clock::now, FLOOR + 5000);
  EXPECT_EQ(fake_clock::sets, 1);
}

TEST_F(TrustedTimeSyncTest, ALostClockIsRestoredFromTheFloorAndReportedLost) {
  fake_nvs::storedFloor = FLOOR;
  fake_clock::now = 5;
  EXPECT_TRUE(trustedtime::init(true));
  EXPECT_EQ(fake_clock::now, FLOOR);
  EXPECT_EQ(fake_clock::sets, 1);
}

TEST_F(TrustedTimeSyncTest, WithoutTheOptionALostClockIsRestoredAndNotReported) {
  fake_nvs::storedFloor = FLOOR;
  fake_clock::now = 5;
  EXPECT_FALSE(trustedtime::init());
  EXPECT_EQ(fake_clock::now, FLOOR);
}

TEST_F(TrustedTimeSyncTest, WithNoFloorALostClockIsLeftAloneAndNotReported) {
  fake_clock::now = 100;
  EXPECT_FALSE(trustedtime::init(true));
  EXPECT_EQ(fake_clock::now, 100);
  EXPECT_EQ(fake_clock::sets, 0);
}

TEST_F(TrustedTimeSyncTest, AFloorBelowTheValidWindowIsIgnored) {
  fake_nvs::storedFloor = 1000;
  fake_clock::now = 5;
  EXPECT_FALSE(trustedtime::init(true));
  EXPECT_EQ(fake_clock::now, 5);
  EXPECT_EQ(fake_clock::sets, 0);
}
