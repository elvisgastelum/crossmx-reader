#include <KOReaderSyncClient.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <memory>
#include <vector>

#include "StatsCache.h"
#include "StatsMath.h"
#include "StatsMerge.h"
#include "StatsParsers.h"
#include "StatsSource.h"

// StatsSource::build: local stats plus the cached other-device records. This device is never
// counted twice, each other device once, and day sets join without double counting.

namespace {

using StatsMath::NO_DAY;
using StatsMerge::Scope;

constexpr int32_t kToday = 9800;  // a Thursday
constexpr char kOwnId[] = "AABBCCDDEEFF";
constexpr char kX4[] = "X4DEVICE01";
// Calendar cell of today: Monday-first weeks, this week last.
const size_t kTodayCell = StatsMath::CALENDAR_DAYS - 7 + StatsMath::weekday(kToday);

// The records StatsSource reads through Server::readDevice (a captureless function).
std::vector<statsParsers::DeviceStats> g_records;

bool readRecord(const size_t index, statsParsers::DeviceStats& out) {
  if (index >= g_records.size()) return false;
  out = g_records[index];
  return true;
}

// A record the reader cannot return, as after a failed fetch.
bool readNothing(const size_t, statsParsers::DeviceStats&) { return false; }

// A local cache Summary with the given reading days (ascending), 600 s each.
std::unique_ptr<StatsCache::Summary> localWith(std::initializer_list<int32_t> days) {
  auto summary = std::make_unique<StatsCache::Summary>();
  for (const int32_t d : days) {
    summary->days[summary->dayCount] = static_cast<uint16_t>(d);
    summary->daySeconds[summary->dayCount] = 600;
    summary->dayCount++;
  }
  summary->readingDays = summary->dayCount;
  summary->sessions = summary->dayCount;
  summary->seconds = uint64_t{600} * summary->dayCount;
  summary->pages = 5 * summary->dayCount;
  summary->tod[StatsMath::MORNING] = static_cast<uint32_t>(summary->seconds);
  summary->dow[3] = static_cast<uint32_t>(summary->seconds);
  return summary;
}

// A device record whose day N seconds are daySeconds[N] (day lastDay - N).
statsParsers::DeviceStats record(const char* id, const uint32_t sessions, const uint32_t seconds, const uint32_t pages,
                                 const int32_t lastDay, std::initializer_list<uint32_t> daySeconds) {
  statsParsers::DeviceStats d{};
  snprintf(d.device.id, sizeof(d.device.id), "%s", id);
  d.sessions = sessions;
  d.seconds = seconds;
  d.pages = pages;
  d.lastDay = lastDay;
  size_t n = 0;
  for (const uint32_t s : daySeconds) d.daySeconds[n++] = s;
  return d;
}

statsParsers::Summary summaryOf(std::initializer_list<const char*> ids) {
  statsParsers::Summary summary{};
  for (const char* id : ids) {
    snprintf(summary.devices[summary.deviceCount].id, sizeof(summary.devices[0].id), "%s", id);
    summary.deviceCount++;
  }
  summary.devicesTotal = summary.deviceCount;
  return summary;
}

statsParsers::Overview overviewAt(const int32_t anchor) {
  statsParsers::Overview overview{};
  overview.anchorDay = anchor;
  overview.days = statsParsers::MAX_OVERVIEW_DAYS;
  overview.historyBytes = statsParsers::OVERVIEW_HISTORY_BYTES;
  return overview;
}

void setServerDay(statsParsers::Overview& overview, const int32_t day) {
  const uint32_t back = static_cast<uint32_t>(overview.anchorDay - day);
  overview.history[back / 8] |= static_cast<uint8_t>(1u << (back % 8));
}

// The server cache over g_records. scratch receives each record in turn.
StatsSource::Server serverOf(const statsParsers::Summary* summary, const statsParsers::Overview* overview,
                             statsParsers::DeviceStats& scratch) {
  StatsSource::Server server;
  server.summary = summary;
  server.overview = overview;
  server.deviceCount = g_records.size();
  server.readDevice = readRecord;
  server.scratch = &scratch;
  server.ownId = kOwnId;
  return server;
}

void expectSameDays(const StatsMath::ScreenDays& want, const StatsMath::ScreenDays& got) {
  EXPECT_EQ(want.todaySeconds, got.todaySeconds);
  for (size_t i = 0; i < StatsMath::RECENT_DAYS; i++) EXPECT_EQ(want.lastDaysSeconds[i], got.lastDaysSeconds[i]) << i;
  EXPECT_EQ(want.sevenDayAvgSeconds, got.sevenDayAvgSeconds);
  EXPECT_EQ(want.thisWeekSeconds, got.thisWeekSeconds);
  EXPECT_EQ(want.currentStreak, got.currentStreak);
  EXPECT_EQ(want.longestStreak, got.longestStreak);
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) EXPECT_EQ(want.tod[i], got.tod[i]) << i;
  for (size_t i = 0; i < 7; i++) EXPECT_EQ(want.dow[i], got.dow[i]) << i;
  for (size_t i = 0; i < StatsMath::CALENDAR_DAYS; i++) EXPECT_EQ(want.calendar[i], got.calendar[i]) << i;
}

// The view of a device that read only its own days: local figures, this-device scope.
void expectLocalView(const StatsCache::Summary& local, const StatsSource::View& view) {
  StatsMath::ScreenDays expected;
  ASSERT_TRUE(local.screenDays(true, kToday, expected));
  EXPECT_EQ(Scope::THIS_DEVICE, view.scope);
  EXPECT_EQ(0u, view.otherDevices);
  EXPECT_EQ(local.sessions, view.sessions);
  EXPECT_EQ(local.seconds, view.seconds);
  EXPECT_EQ(local.pages, view.pages);
  EXPECT_EQ(local.readingDays, view.readingDays);
  EXPECT_TRUE(view.hasDays);
  expectSameDays(expected, view.days);
  for (size_t i = 0; i < StatsMath::CALENDAR_DAYS; i++) {
    uint32_t seconds = 0;
    for (uint16_t n = 0; n < local.dayCount; n++) {
      const int32_t cell = local.days[n] - (kToday - static_cast<int32_t>(StatsMath::weekday(kToday)) -
                                            static_cast<int32_t>(StatsMath::CALENDAR_DAYS - 7));
      if (cell == static_cast<int32_t>(i)) seconds += local.daySeconds[n];
    }
    EXPECT_EQ(seconds, view.calendarSeconds[i]) << i;
  }
}

class StatsSourceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    g_records.clear();
  }

  statsParsers::DeviceStats scratch{};
  StatsSource::View view;
};

// Local days kToday-1 and kToday (600 s each) plus the X4: 3 sessions, 1800 s, 20 pages, evening
// time, days kToday-1 (900 s) and kToday-2 (900 s). Every sum is local + X4 exactly.
statsParsers::DeviceStats x4Record() {
  statsParsers::DeviceStats x4 = record(kX4, 3, 1800, 20, kToday - 1, {900, 900});
  x4.tod[StatsMath::EVENING] = 1800;
  x4.dow[3] = 1800;
  return x4;
}

void expectLocalPlusX4(const StatsSource::View& v) {
  EXPECT_EQ(Scope::ALL_DEVICES, v.scope);
  EXPECT_EQ(1u, v.otherDevices);
  EXPECT_EQ(2u + 3u, v.sessions);
  EXPECT_EQ(1200u + 1800u, v.seconds);
  EXPECT_EQ(10u + 20u, v.pages);
  EXPECT_EQ(3u, v.readingDays);  // kToday-2 comes from the X4
  EXPECT_TRUE(v.hasDays);
  EXPECT_EQ(1200u, v.days.tod[StatsMath::MORNING]);
  EXPECT_EQ(1800u, v.days.tod[StatsMath::EVENING]);
  EXPECT_EQ(0u, v.days.tod[StatsMath::AFTERNOON]);
  EXPECT_EQ(0u, v.days.tod[StatsMath::NIGHT]);
  EXPECT_EQ(1200u + 1800u, v.days.dow[3]);
  EXPECT_EQ(0u, v.days.dow[2]);
  EXPECT_EQ(600u, v.days.todaySeconds);
  EXPECT_EQ(600u, v.days.lastDaysSeconds[6]);
  EXPECT_EQ(1500u, v.days.lastDaysSeconds[5]);
  EXPECT_EQ(900u, v.days.lastDaysSeconds[4]);
  EXPECT_EQ(0u, v.days.lastDaysSeconds[3]);
  EXPECT_EQ(3000u, v.days.thisWeekSeconds);  // Tuesday through Thursday
  EXPECT_EQ(3000u / 7, v.days.sevenDayAvgSeconds);
  EXPECT_EQ(600u, v.calendarSeconds[kTodayCell]);
  EXPECT_EQ(1500u, v.calendarSeconds[kTodayCell - 1]);
  EXPECT_EQ(900u, v.calendarSeconds[kTodayCell - 2]);
  EXPECT_EQ(0u, v.calendarSeconds[kTodayCell - 3]);
  EXPECT_EQ(1, v.days.calendar[kTodayCell]);
  EXPECT_EQ(1, v.days.calendar[kTodayCell - 1]);
  EXPECT_EQ(1, v.days.calendar[kTodayCell - 2]);
  EXPECT_EQ(0, v.days.calendar[kTodayCell - 3]);
  EXPECT_EQ(3u, v.days.currentStreak);
  EXPECT_EQ(3u, v.days.longestStreak);
}

// ---- This device and the shared session id ----

TEST_F(StatsSourceTest, NeverCountsThisDeviceTwice) {
  auto local = localWith({kToday - 1, kToday});
  const statsParsers::Summary summary = summaryOf({kOwnId, kX4});

  // This device's own server record: older than, equal to and newer than the local log. The
  // lowercase id proves the match ignores case. None of it may reach the view.
  statsParsers::DeviceStats older = record(kOwnId, 1, 100, 1, kToday, {100});
  statsParsers::DeviceStats equal = record("aabbccddeeff", 2, 1200, 10, kToday, {600, 600});
  equal.tod[StatsMath::MORNING] = 1200;
  equal.dow[3] = 1200;
  statsParsers::DeviceStats newer = record(kOwnId, 50, 9000, 90, kToday - 5, {7000});
  newer.tod[StatsMath::NIGHT] = 9000;
  newer.dow[6] = 9000;

  for (const statsParsers::DeviceStats& own : {older, equal, newer}) {
    g_records = {own, x4Record()};
    StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
    expectLocalPlusX4(view);
  }
}

TEST_F(StatsSourceTest, NeverAddsTheSharedSessionId) {
  auto local = localWith({kToday - 1, kToday});
  const statsParsers::Summary summary = summaryOf({KOReaderSyncClient::DEVICE_ID, kX4});
  statsParsers::DeviceStats shared = record(KOReaderSyncClient::DEVICE_ID, 40, 8000, 80, kToday - 4, {5000});
  shared.tod[StatsMath::NIGHT] = 8000;
  shared.dow[0] = 8000;
  g_records = {shared, x4Record()};

  StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
  expectLocalPlusX4(view);
  EXPECT_EQ(0u, view.calendarSeconds[kTodayCell - 4]);
}

// ---- Other devices ----

TEST_F(StatsSourceTest, AddsEachOtherDeviceOnce) {
  auto local = localWith({kToday - 1, kToday});
  const statsParsers::Summary summary = summaryOf({"PHONE0001", "TABLET0002"});
  statsParsers::DeviceStats phone = record("PHONE0001", 4, 2000, 8, kToday, {300, 200, 0, 100});
  phone.tod[StatsMath::AFTERNOON] = 2000;
  phone.dow[3] = 2000;
  statsParsers::DeviceStats tablet = record("TABLET0002", 1, 500, 2, kToday - 1, {400});
  tablet.tod[StatsMath::NIGHT] = 500;
  tablet.dow[2] = 500;
  // A second record for the phone, in another case: it must not add again.
  statsParsers::DeviceStats again = record("phone0001", 100, 99999, 99, kToday, {9999});
  again.tod[StatsMath::MORNING] = 99999;
  again.dow[0] = 99999;
  g_records = {phone, tablet, again};

  StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
  EXPECT_EQ(Scope::ALL_DEVICES, view.scope);
  EXPECT_EQ(2u, view.otherDevices);
  EXPECT_EQ(2u + 4u + 1u, view.sessions);
  EXPECT_EQ(1200u + 2000u + 500u, view.seconds);
  EXPECT_EQ(10u + 8u + 2u, view.pages);
  EXPECT_EQ(3u, view.readingDays);  // kToday-3 comes from the phone
  EXPECT_TRUE(view.hasDays);
  EXPECT_EQ(1200u, view.days.tod[StatsMath::MORNING]);
  EXPECT_EQ(2000u, view.days.tod[StatsMath::AFTERNOON]);
  EXPECT_EQ(0u, view.days.tod[StatsMath::EVENING]);
  EXPECT_EQ(500u, view.days.tod[StatsMath::NIGHT]);
  EXPECT_EQ(1200u + 2000u, view.days.dow[3]);
  EXPECT_EQ(500u, view.days.dow[2]);
  EXPECT_EQ(0u, view.days.dow[0]);
  EXPECT_EQ(600u + 300u, view.calendarSeconds[kTodayCell]);
  EXPECT_EQ(600u + 200u + 400u, view.calendarSeconds[kTodayCell - 1]);
  EXPECT_EQ(0u, view.calendarSeconds[kTodayCell - 2]);
  EXPECT_EQ(100u, view.calendarSeconds[kTodayCell - 3]);
  EXPECT_EQ(900u, view.days.todaySeconds);
  EXPECT_EQ(900u, view.days.lastDaysSeconds[6]);
  EXPECT_EQ(1200u, view.days.lastDaysSeconds[5]);
  EXPECT_EQ(0u, view.days.lastDaysSeconds[4]);
  EXPECT_EQ(100u, view.days.lastDaysSeconds[3]);
  EXPECT_EQ(2200u, view.days.thisWeekSeconds);
  EXPECT_EQ(2200u / 7, view.days.sevenDayAvgSeconds);
  EXPECT_EQ(2u, view.days.currentStreak);
  EXPECT_EQ(2u, view.days.longestStreak);
}

TEST_F(StatsSourceTest, DropsADeviceTheNewestSummaryDoesNotList) {
  auto local = localWith({kToday - 1, kToday});
  statsParsers::DeviceStats ghost = record("GHOST00001", 9, 7777, 70, kToday - 6, {4000});
  ghost.tod[StatsMath::NIGHT] = 7777;
  g_records = {ghost, x4Record()};

  const statsParsers::Summary listed = summaryOf({kX4});
  StatsSource::build(*local, kToday, serverOf(&listed, nullptr, scratch), view);
  expectLocalPlusX4(view);
  EXPECT_EQ(0u, view.calendarSeconds[kTodayCell - 6]);

  // The same record counts once the summary lists it.
  const statsParsers::Summary both = summaryOf({kX4, "GHOST00001"});
  StatsSource::build(*local, kToday, serverOf(&both, nullptr, scratch), view);
  EXPECT_EQ(2u, view.otherDevices);
  EXPECT_EQ(2u + 3u + 9u, view.sessions);
  EXPECT_EQ(1200u + 1800u + 7777u, view.seconds);
  EXPECT_EQ(10u + 20u + 70u, view.pages);
  EXPECT_EQ(7777u, view.days.tod[StatsMath::NIGHT]);
  EXPECT_EQ(4000u, view.calendarSeconds[kTodayCell - 6]);
}

// ---- Falling back to local ----

TEST_F(StatsSourceTest, NoServerDataStaysLocal) {
  auto local = localWith({kToday - 1, kToday});
  g_records = {x4Record()};
  statsParsers::Overview overview = overviewAt(kToday);
  setServerDay(overview, kToday - 5);
  overview.readingDays = 400;
  overview.currentStreak = 9;
  overview.longestStreak = 30;

  // Without a cached summary the overview and the records are not used either.
  StatsSource::build(*local, kToday, serverOf(nullptr, &overview, scratch), view);
  expectLocalView(*local, view);
  StatsSource::build(*local, kToday, serverOf(nullptr, nullptr, scratch), view);
  expectLocalView(*local, view);

  g_records.clear();
  StatsSource::build(*local, kToday, serverOf(nullptr, nullptr, scratch), view);
  expectLocalView(*local, view);
}

TEST_F(StatsSourceTest, ASkippedDeviceStaysLocal) {
  auto local = localWith({kToday - 1, kToday});
  g_records = {x4Record()};
  const statsParsers::Summary summary = summaryOf({kX4});
  statsParsers::Overview overview = overviewAt(kToday);
  overview.readingDays = 400;
  overview.longestStreak = 30;

  // A cut device list would leave a device out under "All Devices".
  StatsSource::Server server = serverOf(&summary, &overview, scratch);
  server.devicesSkipped = 1;
  StatsSource::build(*local, kToday, server, view);
  expectLocalView(*local, view);
}

TEST_F(StatsSourceTest, AListedDeviceWithoutARecordAddsNothing) {
  auto local = localWith({kToday - 1, kToday});
  g_records = {x4Record()};
  // PHONE0001 is listed but has no record, like a reader that only uploads sessions
  // (docs/API.md): it adds nothing, and the view still covers every snapshot.
  const statsParsers::Summary summary = summaryOf({"PHONE0001", kOwnId, KOReaderSyncClient::DEVICE_ID, kX4});
  StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
  EXPECT_EQ(Scope::ALL_DEVICES, view.scope);
  EXPECT_EQ(1u, view.otherDevices);
  EXPECT_EQ(2u + 3u, view.sessions);
}

TEST_F(StatsSourceTest, AnUnreadableRecordAddsNothing) {
  auto local = localWith({kToday - 1, kToday});
  g_records = {x4Record()};
  const statsParsers::Summary summary = summaryOf({kX4});
  StatsSource::Server server = serverOf(&summary, nullptr, scratch);
  server.readDevice = readNothing;  // deviceCount is 1, but the reader returns false for it

  StatsSource::build(*local, kToday, server, view);
  EXPECT_EQ(Scope::ALL_DEVICES, view.scope);
  EXPECT_EQ(0u, view.otherDevices);
  EXPECT_EQ(local->sessions, view.sessions);
  EXPECT_EQ(local->seconds, view.seconds);
  EXPECT_EQ(local->pages, view.pages);
  EXPECT_EQ(local->readingDays, view.readingDays);
}

TEST_F(StatsSourceTest, ACutDeviceListStaysLocal) {
  auto local = localWith({kToday - 1, kToday});
  g_records = {x4Record()};
  // The summary holds one device of two: every listed device has a record, but the list is cut.
  statsParsers::Summary summary = summaryOf({kX4});
  summary.devicesTotal = 2;

  StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
  expectLocalView(*local, view);
}

// ---- Day sets ----

TEST_F(StatsSourceTest, ADayOnTwoDevicesCountsOnce) {
  auto local = localWith({kToday - 1, kToday});
  const statsParsers::Summary summary = summaryOf({"PHONE0001"});
  g_records = {record("PHONE0001", 2, 600, 4, kToday, {300, 300})};

  StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
  EXPECT_EQ(Scope::ALL_DEVICES, view.scope);
  EXPECT_EQ(1u, view.otherDevices);
  EXPECT_EQ(2u, view.readingDays);
  EXPECT_EQ(2u, view.days.currentStreak);
  EXPECT_EQ(2u, view.days.longestStreak);
  EXPECT_EQ(1, view.days.calendar[kTodayCell]);
  EXPECT_EQ(1, view.days.calendar[kTodayCell - 1]);
  EXPECT_EQ(0, view.days.calendar[kTodayCell - 2]);
  EXPECT_EQ(900u, view.calendarSeconds[kTodayCell]);
  EXPECT_EQ(900u, view.calendarSeconds[kTodayCell - 1]);
}

TEST_F(StatsSourceTest, AnotherDevicesDaysJoinStreaksAndCalendar) {
  // This device read three and two days ago; another device read yesterday and today.
  auto local = localWith({kToday - 3, kToday - 2});
  const statsParsers::Summary summary = summaryOf({"PHONE0001"});
  // Day kToday-4 holds 0 seconds: it is no reading day.
  g_records = {record("PHONE0001", 2, 200, 3, kToday, {100, 100, 0, 0, 0})};

  StatsSource::build(*local, kToday, serverOf(&summary, nullptr, scratch), view);
  EXPECT_EQ(4u, view.days.currentStreak);
  EXPECT_EQ(4u, view.days.longestStreak);
  EXPECT_EQ(4u, view.readingDays);
  EXPECT_EQ(0, view.days.calendar[kTodayCell - 4]);
  for (size_t back = 0; back < 4; back++) EXPECT_EQ(1, view.days.calendar[kTodayCell - back]) << back;
  EXPECT_EQ(0, view.days.calendar[kTodayCell + 1]);  // after today
  EXPECT_EQ(100u, view.calendarSeconds[kTodayCell]);
  EXPECT_EQ(100u, view.calendarSeconds[kTodayCell - 1]);
  EXPECT_EQ(600u, view.calendarSeconds[kTodayCell - 2]);
  EXPECT_EQ(600u, view.calendarSeconds[kTodayCell - 3]);
}

TEST_F(StatsSourceTest, OverviewHistoryJoinsTheSameWay) {
  auto local = localWith({kToday - 3, kToday - 2});
  const statsParsers::Summary summary = summaryOf({});
  statsParsers::Overview overview = overviewAt(kToday);
  setServerDay(overview, kToday - 3);  // also read here: counts once
  setServerDay(overview, kToday - 1);
  setServerDay(overview, kToday);
  overview.readingDays = 3;
  overview.currentStreak = 2;
  overview.longestStreak = 2;

  StatsSource::build(*local, kToday, serverOf(&summary, &overview, scratch), view);
  EXPECT_EQ(Scope::ALL_DEVICES, view.scope);
  EXPECT_EQ(0u, view.otherDevices);
  EXPECT_EQ(4u, view.days.currentStreak);
  EXPECT_EQ(4u, view.days.longestStreak);
  EXPECT_EQ(4u, view.readingDays);
  for (size_t back = 0; back < 4; back++) EXPECT_EQ(1, view.days.calendar[kTodayCell - back]) << back;
  EXPECT_EQ(0, view.days.calendar[kTodayCell - 4]);
  // The overview gives no seconds for the days it marks read.
  EXPECT_EQ(0u, view.calendarSeconds[kTodayCell]);
  EXPECT_EQ(0u, view.calendarSeconds[kTodayCell - 1]);
  EXPECT_EQ(600u, view.calendarSeconds[kTodayCell - 2]);
  EXPECT_EQ(0u, view.days.todaySeconds);
}

TEST_F(StatsSourceTest, OverviewTotalsAreFloors) {
  auto local = localWith({kToday});
  const statsParsers::Summary summary = summaryOf({});
  // Anchored yesterday: its run of 9 ended before today, so it does not raise the current streak.
  statsParsers::Overview overview = overviewAt(kToday - 1);
  overview.readingDays = 400;
  overview.currentStreak = 9;
  overview.longestStreak = 30;

  StatsSource::build(*local, kToday, serverOf(&summary, &overview, scratch), view);
  EXPECT_EQ(1u, view.days.currentStreak);
  EXPECT_EQ(30u, view.days.longestStreak);
  EXPECT_EQ(400u, view.readingDays);

  // Anchored today, the server's run holds even beyond its history window.
  overview.anchorDay = kToday;
  StatsSource::build(*local, kToday, serverOf(&summary, &overview, scratch), view);
  EXPECT_EQ(9u, view.days.currentStreak);
  EXPECT_EQ(30u, view.days.longestStreak);
  EXPECT_EQ(400u, view.readingDays);

  // Floors never lower a larger joined figure.
  overview.readingDays = 0;
  overview.longestStreak = 0;
  overview.currentStreak = 0;
  StatsSource::build(*local, kToday, serverOf(&summary, &overview, scratch), view);
  EXPECT_EQ(1u, view.days.currentStreak);
  EXPECT_EQ(1u, view.days.longestStreak);
  EXPECT_EQ(1u, view.readingDays);
}

// ---- No clock ----

TEST_F(StatsSourceTest, NoClockKeepsTotalsAndNoDays) {
  auto local = localWith({kToday - 1, kToday});
  const statsParsers::Summary summary = summaryOf({kX4});
  g_records = {x4Record()};

  StatsSource::build(*local, NO_DAY, serverOf(&summary, nullptr, scratch), view);
  EXPECT_EQ(Scope::ALL_DEVICES, view.scope);
  EXPECT_EQ(1u, view.otherDevices);
  EXPECT_EQ(2u + 3u, view.sessions);
  EXPECT_EQ(1200u + 1800u, view.seconds);
  EXPECT_EQ(10u + 20u, view.pages);
  EXPECT_EQ(local->readingDays, view.readingDays);
  EXPECT_FALSE(view.hasDays);
  expectSameDays(StatsMath::ScreenDays{}, view.days);
  for (size_t i = 0; i < StatsMath::CALENDAR_DAYS; i++) EXPECT_EQ(0u, view.calendarSeconds[i]) << i;
}

}  // namespace
