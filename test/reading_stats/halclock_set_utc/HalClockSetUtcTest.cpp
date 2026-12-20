// HalClock::setUtc() against the real lib/hal/HalClock.cpp with a host stand-in for the chip.
#include <Arduino.h>
#include <Rtc.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include "lib/hal/HalClock.h"

namespace {
constexpr time_t FRIDAY_2027_01_15_08_00 = 1800000000;  // 2027-01-15 08:00:00 UTC

class HalClockSetUtcTest : public ::testing::Test {
 protected:
  HalClock clock;

  void SetUp() override {
    fake_arduino::ticks = 1000;
    fake_arduino::delays = 0;
    fake_arduino::configurations = 0;
    fake_rtc::present = true;
    fake_rtc::setSucceeds = true;
    fake_rtc::chip = fake_rtc::DateTime{};
    fake_rtc::nowCalls = 0;
    fake_rtc::setCalls = 0;
    fake_wifi::statusCalls = 0;
    fake_sntp::reads = 0;
    clock.begin();
  }
};
}  // namespace

TEST_F(HalClockSetUtcTest, WritesAChipThatHadNoPlausibleDate) {
  ASSERT_EQ(fake_rtc::chip.year, 2000);  // unset chip
  EXPECT_TRUE(clock.setUtc(FRIDAY_2027_01_15_08_00));
  EXPECT_EQ(fake_rtc::setCalls, 1);
  EXPECT_EQ(fake_rtc::chip.year, 2027);
  EXPECT_EQ(fake_rtc::chip.month, 1);
  EXPECT_EQ(fake_rtc::chip.day, 15);
  EXPECT_EQ(fake_rtc::chip.hour, 8);
  EXPECT_EQ(fake_rtc::chip.minute, 0);
  EXPECT_EQ(fake_rtc::chip.second, 0);
  EXPECT_EQ(fake_rtc::chip.weekday, 5);
}

TEST_F(HalClockSetUtcTest, WritesTheChipWithoutTheBlockingNtpPath) {
  EXPECT_TRUE(clock.setUtc(FRIDAY_2027_01_15_08_00));
  EXPECT_EQ(fake_arduino::delays, 0);
  EXPECT_EQ(fake_arduino::ticks, 1000u);
  EXPECT_EQ(fake_arduino::configurations, 0);
  EXPECT_EQ(fake_sntp::reads, 0);
  EXPECT_EQ(fake_wifi::statusCalls, 0);
}

TEST_F(HalClockSetUtcTest, DropsTheReadCacheSoTheNextReadComesFromTheChip) {
  time_t before = 0;
  ASSERT_TRUE(clock.utcNow(before));  // fills the cache from the unset chip
  ASSERT_EQ(fake_rtc::nowCalls, 1);

  ASSERT_TRUE(clock.setUtc(FRIDAY_2027_01_15_08_00));
  time_t after = 0;
  ASSERT_TRUE(clock.utcNow(after));
  EXPECT_EQ(after, FRIDAY_2027_01_15_08_00);
  EXPECT_EQ(fake_rtc::nowCalls, 2);  // polled again at once, not after 10 s
}

TEST_F(HalClockSetUtcTest, LeavesTheSystemClockAndTimezoneAlone) {
  setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1);
  tzset();
  const time_t before = time(nullptr);
  ASSERT_TRUE(clock.setUtc(FRIDAY_2027_01_15_08_00));
  const time_t after = time(nullptr);
  EXPECT_GE(after, before);
  EXPECT_LT(after - before, 5);  // the host clock only moved by its own ticking, not to the chip value
  EXPECT_STREQ(getenv("TZ"), "EST5EDT,M3.2.0,M11.1.0");
}

TEST_F(HalClockSetUtcTest, ReturnsFalseWithoutAChipAndTouchesNothing) {
  fake_rtc::present = false;
  clock.begin();
  EXPECT_FALSE(clock.setUtc(FRIDAY_2027_01_15_08_00));
  EXPECT_EQ(fake_rtc::setCalls, 0);
}

TEST_F(HalClockSetUtcTest, ReturnsFalseWhenTheChipWriteFails) {
  fake_rtc::setSucceeds = false;
  EXPECT_FALSE(clock.setUtc(FRIDAY_2027_01_15_08_00));
  EXPECT_EQ(fake_rtc::setCalls, 1);
  EXPECT_EQ(fake_rtc::chip.year, 2000);

  time_t out = 0;
  ASSERT_TRUE(clock.utcNow(out));  // the cache still reads the chip, not the failed value
  EXPECT_EQ(out, 946684800);
}

TEST_F(HalClockSetUtcTest, RejectsAnEpochOutsideTheChipCalendar) {
  EXPECT_FALSE(clock.setUtc(-1));
  EXPECT_FALSE(clock.setUtc(0));
  EXPECT_FALSE(clock.setUtc(946684799));   // 1999-12-31 23:59:59
  EXPECT_FALSE(clock.setUtc(4102444800));  // 2100-01-01 00:00:00
  EXPECT_EQ(fake_rtc::setCalls, 0);
}

TEST_F(HalClockSetUtcTest, AcceptsTheFirstAndLastSecondOfTheChipCalendar) {
  EXPECT_TRUE(clock.setUtc(946684800));
  EXPECT_EQ(fake_rtc::chip.year, 2000);
  EXPECT_EQ(fake_rtc::chip.weekday, 6);  // Saturday
  EXPECT_TRUE(clock.setUtc(4102444799));
  EXPECT_EQ(fake_rtc::chip.year, 2099);
  EXPECT_EQ(fake_rtc::chip.month, 12);
  EXPECT_EQ(fake_rtc::chip.day, 31);
  EXPECT_EQ(fake_rtc::chip.second, 59);
}
