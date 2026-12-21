// The Clock screen model: date checks, local/UTC conversion, field stepping and the note and sync row logic.
#include <HalClock.h>
#include <I18n.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "ClockPolicy.h"
#include "ClockSetModel.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/DateFormat.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {
constexpr int64_t JAN_15_2027_0800_UTC = 1800000000;
constexpr const char* CET = "CET-1CEST,M3.5.0,M10.5.0/3";

using clockSet::Field;
using clockSet::Fields;

void powerLoss() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
}

void setTz(const char* tz) {
  setenv("TZ", tz, 1);
  tzset();
}

class ClockSetModelTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_nvs::clearKeyed();
    fake_random::next = 0xABCD1234;
    fake::now = 0;
    fake::rawTime = 400;  // never synced: time() counts from near 0
    fake::chipNow = 0;
    fake::chipPresent = false;
    fake::chipDisplayCalls = 0;
    setTz("UTC0");
    timeSource::recordStep(0, 0);
    powerLoss();
    manualClock::detail::reset();
    fake::keepsClock = false;
  }

  void TearDown() override { fake::keepsClock = false; }

  static void storeManual(int64_t utc) {
    uint32_t generation = 0;
    ASSERT_EQ(manualClock::store(utc, generation), manualClock::Set::SET);
  }
};

manualClock::CheckResult result(manualClock::Outcome outcome, int64_t diff) {
  return manualClock::CheckResult{outcome, 1, diff, 1};
}
}  // namespace

TEST(ClockSetDateTest, ThirtyDayMonthsRefuseThe31st) {
  for (const int month : {4, 6, 9, 11}) {
    EXPECT_TRUE(clockSet::validDate(2026, month, 30));
    EXPECT_FALSE(clockSet::validDate(2026, month, 31));
  }
}

TEST(ClockSetDateTest, ThirtyOneDayMonthsAcceptThe31st) {
  for (const int month : {1, 3, 5, 7, 8, 10, 12}) EXPECT_TRUE(clockSet::validDate(2026, month, 31));
}

TEST(ClockSetDateTest, FebruaryFollowsLeapYears) {
  EXPECT_TRUE(clockSet::validDate(2028, 2, 29));
  EXPECT_FALSE(clockSet::validDate(2027, 2, 29));
  EXPECT_TRUE(clockSet::validDate(2027, 2, 28));
  EXPECT_TRUE(clockSet::validDate(2028, 2, 28));
}

TEST(ClockSetDateTest, RefusesFieldsAndYearsOutOfRange) {
  EXPECT_FALSE(clockSet::validDate(2026, 0, 1));
  EXPECT_FALSE(clockSet::validDate(2026, 13, 1));
  EXPECT_FALSE(clockSet::validDate(2026, 1, 0));
  EXPECT_FALSE(clockSet::validDate(2024, 6, 15));
  EXPECT_FALSE(clockSet::validDate(2100, 6, 15));
  EXPECT_EQ(clockSet::daysInMonth(2026, 0), 0);
  EXPECT_EQ(clockSet::daysInMonth(2026, 13), 0);
}

TEST_F(ClockSetModelTest, ToUtcAppliesTheTimezoneRule) {
  setTz(CET);
  int64_t utc = 0;
  ASSERT_TRUE(clockSet::toUtc({2026, 1, 15, 12, 0}, utc));
  const int64_t winter = utc;
  ASSERT_TRUE(clockSet::toUtc({2026, 7, 15, 12, 0}, utc));
  const int64_t summer = utc;
  // 11:00Z and 10:00Z the same day: compare against midnight UTC of each date.
  int64_t midnight = 0;
  setTz("UTC0");
  ASSERT_TRUE(clockSet::toUtc({2026, 1, 15, 0, 0}, midnight));
  EXPECT_EQ(winter, midnight + 11 * 3600);
  ASSERT_TRUE(clockSet::toUtc({2026, 7, 15, 0, 0}, midnight));
  EXPECT_EQ(summer, midnight + 10 * 3600);
}

TEST_F(ClockSetModelTest, ToUtcUnderAForcedFixedZone) {
  setTz("UTC-2:00");  // POSIX sign is inverted: UTC+2
  int64_t utc = 0;
  ASSERT_TRUE(clockSet::toUtc({2026, 1, 15, 12, 0}, utc));
  setTz("UTC0");
  int64_t midnight = 0;
  ASSERT_TRUE(clockSet::toUtc({2026, 1, 15, 0, 0}, midnight));
  EXPECT_EQ(utc, midnight + 10 * 3600);
}

TEST_F(ClockSetModelTest, ToLocalRoundTripsAndRejectsAnInvalidDate) {
  setTz(CET);
  const Fields in{2026, 7, 15, 12, 30};
  int64_t utc = 0;
  ASSERT_TRUE(clockSet::toUtc(in, utc));
  Fields out{};
  ASSERT_TRUE(clockSet::toLocal(utc, out));
  EXPECT_EQ(out.year, 2026);
  EXPECT_EQ(out.month, 7);
  EXPECT_EQ(out.day, 15);
  EXPECT_EQ(out.hour, 12);
  EXPECT_EQ(out.minute, 30);
  EXPECT_FALSE(clockSet::toUtc({2027, 2, 29, 12, 0}, utc));
}

TEST(ClockSetStepTest, EachFieldWrapsAtBothEnds) {
  Fields f{2026, 6, 15, 12, 59};
  clockSet::step(f, Field::MINUTE, 1);
  EXPECT_EQ(f.minute, 0);
  clockSet::step(f, Field::MINUTE, -1);
  EXPECT_EQ(f.minute, 59);
  f.hour = 0;
  clockSet::step(f, Field::HOUR, -1);
  EXPECT_EQ(f.hour, 23);
  clockSet::step(f, Field::HOUR, 1);
  EXPECT_EQ(f.hour, 0);
  f.day = 31;
  clockSet::step(f, Field::DAY, 1);
  EXPECT_EQ(f.day, 1);
  clockSet::step(f, Field::DAY, -1);
  EXPECT_EQ(f.day, 31);
  f.month = 12;
  clockSet::step(f, Field::MONTH, 1);
  EXPECT_EQ(f.month, 1);
  clockSet::step(f, Field::MONTH, -1);
  EXPECT_EQ(f.month, 12);
  f.year = clockSet::MAX_YEAR;
  clockSet::step(f, Field::YEAR, 1);
  EXPECT_EQ(f.year, clockSet::MIN_YEAR);
  clockSet::step(f, Field::YEAR, -1);
  EXPECT_EQ(f.year, clockSet::MAX_YEAR);
}

TEST(ClockSetAppliedTest, MapsTheSetOutcome) {
  using manualClock::Set;
  auto a = clockSet::applied(Set::SET, 0);
  EXPECT_EQ(a.note, clockSet::SetNote::SET);
  EXPECT_EQ(a.dated, 0u);
  a = clockSet::applied(Set::SET, 3);
  EXPECT_EQ(a.note, clockSet::SetNote::DATED);
  EXPECT_EQ(a.dated, 3u);
  EXPECT_EQ(clockSet::applied(Set::REJECTED, 5).note, clockSet::SetNote::REJECTED);
  EXPECT_EQ(clockSet::applied(Set::REJECTED, 5).dated, 0u);
  EXPECT_EQ(clockSet::applied(Set::FAILED, 5).note, clockSet::SetNote::FAILED);
  EXPECT_EQ(clockSet::applied(Set::HELD_FAILED, 5).note, clockSet::SetNote::HELD_FAILED);
  EXPECT_EQ(clockSet::applied(Set::HELD_FAILED, 5).dated, 0u);
}

TEST(ClockSetCheckNoteTest, OnlyAcceptedAndCorrectedProduceANote) {
  using manualClock::Outcome;
  EXPECT_EQ(clockSet::checkNote(false, result(Outcome::ACCEPTED, 0)).note, clockSet::CheckNote::NONE);
  EXPECT_EQ(clockSet::checkNote(true, result(Outcome::PENDING, 0)).note, clockSet::CheckNote::NONE);
  EXPECT_EQ(clockSet::checkNote(true, result(Outcome::UNCHECKED, 0)).note, clockSet::CheckNote::NONE);
  EXPECT_EQ(clockSet::checkNote(true, result(Outcome::ACCEPTED, 30)).note, clockSet::CheckNote::ACCEPTED);
}

TEST(ClockSetCheckNoteTest, CorrectedSplitsTheRoundedDifference) {
  using manualClock::Outcome;
  auto info = clockSet::checkNote(true, result(Outcome::CORRECTED, -7500));
  EXPECT_EQ(info.note, clockSet::CheckNote::CORRECTED);
  EXPECT_EQ(info.hours, 2u);
  EXPECT_EQ(info.minutes, 5u);
  info = clockSet::checkNote(true, result(Outcome::CORRECTED, 7530));
  EXPECT_EQ(info.hours, 2u);
  EXPECT_EQ(info.minutes, 6u);
  info = clockSet::checkNote(true, result(Outcome::CORRECTED, 900));
  EXPECT_EQ(info.hours, 0u);
  EXPECT_EQ(info.minutes, 15u);
}

std::string note(const clockSet::Applied& applied, bool hasCheck, const manualClock::CheckResult& check) {
  char buf[96];
  clockSet::formatNote(buf, sizeof(buf), applied, hasCheck, check);
  return buf;
}

TEST(ClockSetFormatNoteTest, AppliedResultWinsOverTheCheck) {
  using clockSet::SetNote;
  const auto accepted = result(manualClock::Outcome::ACCEPTED, 0);
  EXPECT_EQ(note({SetNote::SET, 0}, true, accepted), tr(STR_RS_CLOCK_SET_DONE));
  char dated[96];
  snprintf(dated, sizeof(dated), tr(STR_RS_CLOCK_SET_DATED), 3u);
  EXPECT_EQ(note({SetNote::DATED, 3}, true, accepted), dated);
  EXPECT_EQ(note({SetNote::REJECTED, 0}, true, accepted), tr(STR_RS_CLOCK_SET_REJECTED));
  EXPECT_EQ(note({SetNote::FAILED, 0}, true, accepted), tr(STR_RS_CLOCK_SET_FAILED));
  EXPECT_EQ(note({SetNote::HELD_FAILED, 0}, true, accepted), tr(STR_RS_CLOCK_SET_HELD_FAILED));
}

TEST(ClockSetFormatNoteTest, CheckNotesWhenNothingWasApplied) {
  using manualClock::Outcome;
  const clockSet::Applied none{};
  EXPECT_EQ(note(none, true, result(Outcome::ACCEPTED, 30)), tr(STR_RS_CLOCK_CHECK_ACCEPTED));
  char span[16];
  char want[96];
  snprintf(span, sizeof(span), tr(STR_RS_DURATION_HM), 2u, 5u);
  snprintf(want, sizeof(want), tr(STR_RS_CLOCK_CHECK_CORRECTED), span);
  EXPECT_EQ(note(none, true, result(Outcome::CORRECTED, -7500)), want);
  snprintf(span, sizeof(span), tr(STR_RS_DURATION_M), 15u);
  snprintf(want, sizeof(want), tr(STR_RS_CLOCK_CHECK_CORRECTED), span);
  EXPECT_EQ(note(none, true, result(Outcome::CORRECTED, 900)), want);
}

TEST(ClockSetFormatNoteTest, NoNoteIsEmpty) {
  using manualClock::Outcome;
  const clockSet::Applied none{};
  EXPECT_EQ(note(none, false, result(Outcome::ACCEPTED, 0)), "");
  EXPECT_EQ(note(none, true, result(Outcome::PENDING, 0)), "");
  EXPECT_EQ(note(none, true, result(Outcome::UNCHECKED, 0)), "");
}

TEST_F(ClockSetModelTest, DefaultsAndCurrentWithoutATime) {
  const Fields d = clockSet::defaults();
  EXPECT_EQ(d.year, clockSet::MIN_YEAR);
  EXPECT_EQ(d.month, 1);
  EXPECT_EQ(d.day, 1);
  EXPECT_EQ(d.hour, 12);
  EXPECT_EQ(d.minute, 0);
  const Fields c = clockSet::current();  // X4 never synced shows no time
  EXPECT_EQ(c.year, d.year);
  EXPECT_EQ(c.hour, d.hour);
}

TEST_F(ClockSetModelTest, CurrentFallsBackToDefaultsOnAnInvalidChipDate) {
  fake::chipPresent = true;
  fake::chipNow = 946684800;  // 2000-01-01, an unset chip
  const Fields c = clockSet::current();
  const Fields d = clockSet::defaults();
  EXPECT_EQ(c.year, d.year);
  EXPECT_EQ(c.month, d.month);
  EXPECT_EQ(c.day, d.day);
  EXPECT_EQ(c.hour, d.hour);
  EXPECT_EQ(c.minute, d.minute);
}

TEST_F(ClockSetModelTest, SyncRowX4ShowsTheManualTimeInTheZone) {
  setTz("UTC-2:00");
  storeManual(JAN_15_2027_0800_UTC);
  char buf[12];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
  EXPECT_STREQ(buf, "10:00");
  const Fields c = clockSet::current();
  EXPECT_EQ(c.year, 2027);
  EXPECT_EQ(c.hour, 10);
  EXPECT_EQ(c.minute, 0);
}

TEST_F(ClockSetModelTest, SyncRowX4NeverSyncedIsNotSet) {
  char buf[12] = "untouched";
  EXPECT_FALSE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
}

// After a battery sleep the X4 has only the restored last-known time: the hour reads "Not Set", the date stays.
TEST_F(ClockSetModelTest, SyncRowX4EstimatedIsNotSet) {
  fake::now = JAN_15_2027_0800_UTC - 100;  // the restored floor
  fake::rawTime = JAN_15_2027_0800_UTC;
  ASSERT_EQ(timeState::now().state, timeState::State::Estimated);
  char buf[12] = "untouched";
  EXPECT_FALSE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
  EXPECT_EQ(clockSet::current().year, 2027);  // the Set Time fields still start from the estimate
}

TEST_F(ClockSetModelTest, SyncRowChipBoardNotSyncedWithoutManualIsNotSet) {
  fake::chipPresent = true;
  fake::chipNow = JAN_15_2027_0800_UTC;
  char buf[12];
  EXPECT_FALSE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
}

TEST_F(ClockSetModelTest, SyncRowChipBoardNotSyncedWithManualShowsTheManualTime) {
  fake::chipPresent = true;
  fake::chipNow = 946684800;  // an unset chip
  fake::now = JAN_15_2027_0800_UTC;
  fake::rawTime = JAN_15_2027_0800_UTC;
  storeManual(JAN_15_2027_0800_UTC + 3600);
  char buf[12];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
  EXPECT_STREQ(buf, "09:00");
}

TEST_F(ClockSetModelTest, SyncRowChipBoardSyncedShowsTheChipTime) {
  fake::chipPresent = true;
  fake::chipNow = JAN_15_2027_0800_UTC;
  char buf[12];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), false, true));
  EXPECT_STREQ(buf, "CHIP");
}

TEST_F(ClockSetModelTest, SyncRowTwelveHourForm) {
  storeManual(JAN_15_2027_0800_UTC + 7 * 3600 + 5 * 60);  // 15:05
  char buf[12];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), true, false));
  EXPECT_STREQ(buf, "3:05 PM");
}

// Policy on: the row reads like the clock.
TEST_F(ClockSetModelTest, SyncRowPolicyOnAfterACutIsDashes) {
  fake::keepsClock = true;
  fake::now = JAN_15_2027_0800_UTC - 100;  // the restored floor
  fake::rawTime = JAN_15_2027_0800_UTC;
  ASSERT_EQ(timeState::now().state, timeState::State::Estimated);
  char buf[12];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
  EXPECT_STREQ(buf, "--:--");
}

TEST_F(ClockSetModelTest, SyncRowPolicyOnManualTimeGetsATilde) {
  fake::keepsClock = true;
  setTz("UTC-2:00");
  storeManual(JAN_15_2027_0800_UTC);
  char buf[12];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
  EXPECT_STREQ(buf, "~10:00");
}

TEST_F(ClockSetModelTest, SyncRowPolicyOnLongestTextFitsTextSize) {
  fake::keepsClock = true;
  storeManual(JAN_15_2027_0800_UTC + 4 * 3600);  // noon
  char buf[clockDisplay::TEXT_SIZE];
  ASSERT_TRUE(clockSet::syncRowTime(buf, sizeof(buf), true, false));
  EXPECT_STREQ(buf, "~12:00 PM");
}

TEST_F(ClockSetModelTest, SyncRowPolicyOnNeverSyncedIsNotSet) {
  fake::keepsClock = true;
  char buf[12] = "untouched";
  EXPECT_FALSE(clockSet::syncRowTime(buf, sizeof(buf), false, false));
  EXPECT_STREQ(buf, "untouched");
}

// The usage lines.
namespace {
constexpr int64_t SYNC_1403 = JAN_15_2027_0800_UTC + 6 * 3600 + 3 * 60;

driftLog::Summary sampleSummary() {
  driftLog::Summary summary;
  summary.hasSync = true;
  summary.lastSync = SYNC_1403;
  summary.hasDrift = true;
  summary.driftSeconds = 180;
  summary.driftPerHour = 3.0f;
  summary.hasBatteryUsed = true;
  summary.batteryUsed = 1;
  summary.batteryPerHour = 1.0f;
  return summary;
}

std::string usage(const driftLog::Summary& summary, bool use12Hour = false, size_t size = 192) {
  std::string buf(size, 'x');
  clockSet::formatUsage(buf.data(), buf.size(), summary, use12Hour);
  return buf.c_str();
}

std::string longDate() {
  char date[48];
  DateFormat::formatLongDate(date, sizeof(date), 2027, 1, 15);
  return date;
}
}  // namespace

TEST_F(ClockSetModelTest, UsageShowsTheTicketExample) {
  EXPECT_EQ(usage(sampleSummary()),
            "Last sync: " + longDate() + " 14:03, off by 3m (3.0 min/h)\nLast sleep: 1% battery (1.0% per hour)");
}

TEST_F(ClockSetModelTest, UsageReadsAFastClockLikeASlowOne) {
  driftLog::Summary fast = sampleSummary();
  fast.driftSeconds = -180;
  fast.driftPerHour = -3.0f;
  EXPECT_EQ(usage(fast), usage(sampleSummary()));
}

TEST_F(ClockSetModelTest, UsageFirstSyncHasNoDrift) {
  driftLog::Summary summary = sampleSummary();
  summary.hasDrift = false;
  summary.hasBatteryUsed = false;
  EXPECT_EQ(usage(summary), "Last sync: " + longDate() + " 14:03");
}

TEST_F(ClockSetModelTest, UsageOnlyBattery) {
  driftLog::Summary summary = sampleSummary();
  summary.hasSync = false;
  EXPECT_EQ(usage(summary), "Last sleep: 1% battery (1.0% per hour)");
}

TEST_F(ClockSetModelTest, UsageAChargingSleepHasNoLine) {
  driftLog::Summary summary = sampleSummary();
  summary.hasSync = false;
  summary.batteryUsed = -3;
  EXPECT_EQ(usage(summary), "");
}

TEST_F(ClockSetModelTest, UsageEmptyIsEmpty) { EXPECT_EQ(usage(driftLog::Summary{}), ""); }

TEST_F(ClockSetModelTest, UsageTwelveHour) {
  driftLog::Summary summary = sampleSummary();
  summary.hasBatteryUsed = false;
  EXPECT_EQ(usage(summary, true), "Last sync: " + longDate() + " 2:03 PM, off by 3m (3.0 min/h)");
}

TEST_F(ClockSetModelTest, UsageSmallBufferIsTerminated) {
  const std::string full = usage(sampleSummary());
  const std::string firstLine = full.substr(0, full.find('\n'));
  EXPECT_EQ(usage(sampleSummary(), false, firstLine.size() + 1), firstLine) << "the second line is dropped";
  EXPECT_EQ(usage(sampleSummary(), false, 10), firstLine.substr(0, 9));
  EXPECT_EQ(usage(sampleSummary(), false, 1), "");
}

TEST_F(ClockSetModelTest, UsageSpanishWithTheLongestMonthFitsTheBuffer) {
  I18N.setLanguage(Language::ES);
  driftLog::Summary summary = sampleSummary();
  summary.lastSync = 1822000000;  // September 2027
  summary.driftSeconds = 99 * 3600 + 59 * 60;
  summary.driftPerHour = 123.4f;
  summary.batteryUsed = 100;
  summary.batteryPerHour = 100.0f;
  const std::string text = usage(summary, true);
  I18N.setLanguage(Language::EN);
  EXPECT_NE(text.find('\n'), std::string::npos) << text;
  EXPECT_NE(text.find("batería"), std::string::npos) << text;
  EXPECT_LT(text.size(), 192u);
}
