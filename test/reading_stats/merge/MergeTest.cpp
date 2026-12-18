#include <ArduinoJson.h>
#include <I18n.h>
#include <KOReaderSyncClient.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "FinishedBooksRows.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "StatsMerge.h"
#include "StatsParsers.h"
#include "StatsSource.h"

// Local stats merged with the server cache: this device plus each other device's book rows once,
// the 100% rule, summed weeks, and the no-clock screen rules.

namespace {

using StatsMath::NO_DAY;
namespace rsf = readingstats::finished;

constexpr int32_t kToday = 9800;  // a Thursday
constexpr uint32_t kDaySeconds = 86400;
constexpr int64_t kDayZeroUnix = 946684800;

// Noon UTC of a day number, as the server sends times.
uint32_t unixOf(const int32_t day) {
  return static_cast<uint32_t>(kDayZeroUnix + int64_t{day} * kDaySeconds + kDaySeconds / 2);
}

StatsCache::Book localBook(const char* doc, const bool finished, const int32_t firstDay, const int32_t finishDay,
                           const uint32_t datedSeconds, const uint32_t undatedSeconds, const uint32_t sessions) {
  StatsCache::Book b{};
  snprintf(b.doc, sizeof(b.doc), "%s", doc);
  snprintf(b.title, sizeof(b.title), "%s", "Dune");
  b.firstDay = firstDay;
  b.lastDay = finishDay;
  b.finishDay = finishDay;
  b.seconds = datedSeconds + undatedSeconds;
  b.sessions = sessions;
  b.tod[StatsMath::EVENING] = datedSeconds;
  b.newestWeek = NO_DAY;
  b.finished = finished;
  return b;
}

statsParsers::ActivityBook activityBook(const char* document, const uint16_t percentageBp, const int32_t startDay,
                                        const int32_t finishDay) {
  statsParsers::ActivityBook b{};
  snprintf(b.document, sizeof(b.document), "%s", document);
  b.percentageBp = percentageBp;
  b.startedAt = startDay == NO_DAY ? 0 : unixOf(startDay);
  b.finishedAt = finishDay == NO_DAY ? 0 : unixOf(finishDay);
  return b;
}

bool hasRow(const rsf::BookStatsRows& rows, const char* label) {
  for (uint8_t i = 0; i < rows.count; i++) {
    if (strcmp(rows.rows[i].label, label) == 0) return true;
  }
  return false;
}

const char* valueOf(const rsf::BookStatsRows& rows, const char* label) {
  for (uint8_t i = 0; i < rows.count; i++) {
    if (strcmp(rows.rows[i].label, label) == 0) return rows.rows[i].value;
  }
  return nullptr;
}

constexpr char kDoc[] = "0123456789abcdef0123456789abcdef";
constexpr char kOwnId[] = "AABBCCDDEEFF";
constexpr char kOther[] = "X4DEVICE01";
constexpr char kOther2[] = "X3DEVICE02";

// The records StatsMerge reads through OtherDevices::read (a captureless function).
std::vector<statsParsers::DeviceBooks> g_records;

bool readRecord(const size_t index, statsParsers::DeviceBooks& out) {
  if (index >= g_records.size()) return false;
  out = g_records[index];
  return true;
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

statsParsers::DeviceBook row(const char* document, const uint32_t sessions, const uint32_t seconds,
                             const uint32_t pages = 0, const int32_t newestWeek = NO_DAY,
                             std::initializer_list<uint32_t> weeks = {}) {
  statsParsers::DeviceBook b{};
  snprintf(b.document, sizeof(b.document), "%s", document);
  b.sessions = sessions;
  b.seconds = seconds;
  b.pages = pages;
  b.newestWeek = newestWeek;
  // The listed weeks are the newest ones, oldest first.
  size_t n = StatsCache::BOOK_WEEKS - weeks.size();
  for (const uint32_t w : weeks) b.weekSeconds[n++] = w;
  return b;
}

statsParsers::DeviceBooks device(const char* id, std::initializer_list<statsParsers::DeviceBook> rows,
                                 const bool cut = false) {
  statsParsers::DeviceBooks d{};
  snprintf(d.deviceId, sizeof(d.deviceId), "%s", id);
  for (const auto& r : rows) d.books[d.count++] = r;
  d.cut = cut;
  return d;
}

// OtherDevices over g_records and a summary.
StatsMerge::OtherDevices devicesOf(const statsParsers::Summary& summary, statsParsers::DeviceBooks& scratch) {
  StatsMerge::OtherDevices devices;
  devices.summary = &summary;
  devices.count = g_records.size();
  devices.read = readRecord;
  devices.scratch = &scratch;
  devices.ownId = kOwnId;
  return devices;
}

class StatsMergeTest : public ::testing::Test {
 protected:
  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    I18N.setLanguage(Language::EN);
    g_records.clear();
  }
};

TEST_F(StatsMergeTest, ScopeTexts) {
  EXPECT_STREQ("All Devices", StatsMerge::scopeText(StatsMerge::Scope::ALL_DEVICES));
  EXPECT_STREQ("This Device", StatsMerge::scopeText(StatsMerge::Scope::THIS_DEVICE));
}

// ---- Server books ----

TEST_F(StatsMergeTest, OnlyAHundredPercentCountsAsFinished) {
  auto activity = std::make_unique<statsParsers::Activity>();
  // 99.7% with a finished_at, as the server's own 98% rule marks it: not finished here.
  activity->books[0] = activityBook("aaaa", 9970, kToday - 9, kToday - 1);
  activity->books[1] = activityBook("BBBB", StatsMath::FINISHED_BP, kToday - 9, kToday - 2);
  activity->bookCount = 2;
  activity->booksTotal = 2;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addActivity(*server, *activity));

  ASSERT_EQ(2u, server->count);
  EXPECT_FALSE(server->books[0].finished);
  EXPECT_EQ(NO_DAY, server->books[0].finishDay);
  EXPECT_TRUE(server->books[1].finished);
  EXPECT_EQ(kToday - 2, server->books[1].finishDay);
  EXPECT_EQ(kToday - 9, server->books[1].firstDay);
  EXPECT_EQ(&server->books[1], StatsMerge::find(*server, "bbbb"));  // either case
}

TEST_F(StatsMergeTest, ACutActivityListIsNotMerged) {
  // The parser keeps 32 books but counts them all: a cut list would hide other devices' books.
  auto activity = std::make_unique<statsParsers::Activity>();
  activity->books[0] = activityBook("aaaa", StatsMath::FINISHED_BP, kToday - 9, kToday - 1);
  activity->bookCount = 1;
  activity->booksTotal = 40;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  EXPECT_FALSE(StatsMerge::addActivity(*server, *activity));
  EXPECT_EQ(0u, server->count);

  activity->booksTotal = 1;
  EXPECT_TRUE(StatsMerge::addActivity(*server, *activity));
  EXPECT_EQ(1u, server->count);
}

TEST_F(StatsMergeTest, ABookOnBothSidesCountsOnce) {
  auto activity = std::make_unique<statsParsers::Activity>();
  activity->books[0] = activityBook(kDoc, StatsMath::FINISHED_BP, kToday - 9, kToday - 1);    // also local
  activity->books[1] = activityBook("bbbb", StatsMath::FINISHED_BP, kToday - 9, kToday - 2);  // server only
  activity->books[2] = activityBook("cccc", 5000, kToday - 9, NO_DAY);                        // still open
  activity->bookCount = 3;
  activity->booksTotal = 3;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addActivity(*server, *activity));
  EXPECT_EQ(2u, StatsMerge::serverOnlyFinished(*server));

  // Finished here and on the server: one book.
  EXPECT_TRUE(StatsMerge::claimLocal(*server, localBook(kDoc, true, kToday - 9, kToday - 1, 600, 0, 1)));
  EXPECT_TRUE(server->books[0].matched);
  EXPECT_EQ(1u, StatsMerge::serverOnlyFinished(*server));
  // Open here, finished on the server: counts once, as a local row.
  EXPECT_TRUE(StatsMerge::claimLocal(*server, localBook("BBBB", false, kToday - 9, NO_DAY, 600, 0, 1)));
  EXPECT_EQ(0u, StatsMerge::serverOnlyFinished(*server));
  // Open on both sides, or unknown to the server.
  EXPECT_FALSE(StatsMerge::claimLocal(*server, localBook("cccc", false, kToday - 9, NO_DAY, 600, 0, 1)));
  EXPECT_FALSE(StatsMerge::claimLocal(*server, localBook("dddd", false, kToday - 9, NO_DAY, 600, 0, 1)));
  EXPECT_TRUE(StatsMerge::claimLocal(*server, localBook("eeee", true, kToday - 9, kToday, 600, 0, 1)));
}

TEST_F(StatsMergeTest, NoServerCacheMeansNoServerBooks) {
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  EXPECT_FALSE(StatsMerge::loadServerBooks(*server));
  EXPECT_EQ(0u, server->count);
  StatsMerge::ServerBook entry;
  StatsMerge::OtherWeeks weeks;
  bool found = true;
  EXPECT_FALSE(StatsMerge::loadServerBook(kDoc, entry, found, weeks));
  EXPECT_FALSE(found);
  EXPECT_EQ(NO_DAY, weeks.newestWeek);
}

// ---- Other devices' rows ----

TEST_F(StatsMergeTest, OtherDeviceRowsAreAddedOnceToTheLocalBook) {
  const auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(1u, server->count);
  EXPECT_TRUE(server->books[0].hasRows);

  const StatsCache::Book local = localBook(kDoc, false, kToday - 5, NO_DAY, 600, 0, 2);
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, StatsMerge::find(*server, kDoc), nullptr, merged);
  EXPECT_EQ(1500u, merged.book.seconds);
  EXPECT_EQ(5u, merged.book.sessions);
  EXPECT_TRUE(merged.showSessions);
  EXPECT_TRUE(merged.showTime);
  EXPECT_FALSE(merged.finished);
}

TEST_F(StatsMergeTest, ThisDevicesOwnRowsAreNeverAdded) {
  const auto summary = summaryOf({kOwnId, kOther});
  g_records = {device("aabbccddeeff", {row(kDoc, 3, 900)}), device(kOwnId, {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  EXPECT_EQ(0u, server->count);
}

TEST_F(StatsMergeTest, SharedSessionIdRowsAreNeverAdded) {
  const auto summary = summaryOf({KOReaderSyncClient::DEVICE_ID, kOther});
  g_records = {device(KOReaderSyncClient::DEVICE_ID, {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  EXPECT_EQ(0u, server->count);
}

TEST_F(StatsMergeTest, UnlistedDeviceAndSecondRecordOfADeviceAreSkipped) {
  const auto summary = summaryOf({kOther});
  g_records = {device("UNLISTED", {row(kDoc, 1, 100)}), device(kOther, {row(kDoc, 3, 900)}),
               device("x4device01", {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(1u, server->count);
  EXPECT_EQ(900u, server->books[0].seconds);
  EXPECT_EQ(3u, server->books[0].sessions);
}

TEST_F(StatsMergeTest, TwoOtherDevicesAreBothAdded) {
  const auto summary = summaryOf({kOther, kOther2});
  g_records = {device(kOther, {row(kDoc, 3, 900, 10)}), device(kOther2, {row(kDoc, 1, 100, 5), row("bbbb", 2, 50)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(2u, server->count);
  EXPECT_EQ(1000u, StatsMerge::find(*server, kDoc)->seconds);
  EXPECT_EQ(4u, StatsMerge::find(*server, kDoc)->sessions);
  EXPECT_EQ(15u, StatsMerge::find(*server, kDoc)->pages);
  EXPECT_EQ(50u, StatsMerge::find(*server, "BBBB")->seconds);
}

TEST_F(StatsMergeTest, CutDeviceListOrCutRowsKeepThisDevice) {
  auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();

  StatsMerge::OtherDevices devices = devicesOf(summary, *scratch);
  devices.devicesSkipped = 1;
  EXPECT_FALSE(StatsMerge::addOtherDevices(*server, devices));

  summary.devicesTotal = 3;  // the server lists more devices than were kept
  EXPECT_FALSE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));

  summary.devicesTotal = summary.deviceCount;
  g_records = {device(kOther, {row(kDoc, 3, 900)}, true)};
  EXPECT_FALSE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
}

TEST_F(StatsMergeTest, MissingSummaryKeepsThisDevice) {
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  StatsMerge::OtherDevices devices;
  devices.scratch = scratch.get();
  EXPECT_FALSE(StatsMerge::addOtherDevices(*server, devices));
  StatsMerge::ServerBook entry{};
  StatsMerge::OtherWeeks weeks;
  bool found = false;
  EXPECT_FALSE(StatsMerge::addOtherDevices(kDoc, devices, entry, weeks, found));
  EXPECT_FALSE(found);
}

TEST_F(StatsMergeTest, RowsForABookTheActivityLacksMakeAnEntry) {
  auto activity = std::make_unique<statsParsers::Activity>();
  activity->books[0] = activityBook("aaaa", StatsMath::FINISHED_BP, kToday - 9, kToday - 1);
  activity->bookCount = 1;
  activity->booksTotal = 1;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addActivity(*server, *activity));

  const auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row("aaaa", 2, 60), row("bbbb", 4, 120)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(2u, server->count);
  EXPECT_TRUE(server->books[0].finished);
  EXPECT_EQ(60u, server->books[0].seconds);
  const StatsMerge::ServerBook* added = StatsMerge::find(*server, "bbbb");
  ASSERT_NE(nullptr, added);
  EXPECT_FALSE(added->finished);
  EXPECT_EQ(NO_DAY, added->firstDay);
  EXPECT_EQ(NO_DAY, added->finishDay);
  EXPECT_EQ(120u, added->seconds);
}

TEST_F(StatsMergeTest, NoRoomReturnsFalse) {
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  for (size_t i = 0; i < StatsMerge::MAX_SERVER_BOOKS - 1; i++) {
    server->books[server->count] = StatsMerge::ServerBook{};
    snprintf(server->books[server->count].document, sizeof(server->books[0].document), "doc%zu", i);
    server->count++;
  }
  const auto summary = summaryOf({kOther});
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  g_records = {device(kOther, {row("doc0", 1, 10), row("new1", 1, 10)})};  // one fits
  EXPECT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  EXPECT_EQ(StatsMerge::MAX_SERVER_BOOKS, server->count);
  g_records = {device(kOther, {row("new2", 1, 10)})};
  EXPECT_FALSE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
}

TEST_F(StatsMergeTest, FinishedRuleIsUnchanged) {
  // Other devices' rows alone never finish a book.
  const auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row(kDoc, 9, 9000, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  const StatsCache::Book open = localBook(kDoc, false, kToday - 5, NO_DAY, 600, 0, 2);
  EXPECT_FALSE(StatsMerge::claimLocal(*server, open));
  EXPECT_EQ(0u, StatsMerge::serverOnlyFinished(*server));
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(open, StatsMerge::find(*server, kDoc), nullptr, merged);
  EXPECT_FALSE(merged.finished);

  // The activity at 100% finishes it; so does a local finish.
  StatsMerge::find(*server, kDoc)->finished = true;
  StatsMerge::mergeBook(open, StatsMerge::find(*server, kDoc), nullptr, merged);
  EXPECT_TRUE(merged.finished);
  StatsMerge::find(*server, kDoc)->finished = false;
  StatsMerge::mergeBook(localBook(kDoc, true, kToday - 5, kToday, 600, 0, 2), StatsMerge::find(*server, kDoc), nullptr,
                        merged);
  EXPECT_TRUE(merged.finished);
}

TEST_F(StatsMergeTest, ServerFinishCountsForALocalBookStillOpen) {
  const StatsCache::Book local = localBook(kDoc, false, kToday - 5, NO_DAY, 1200, 0, 3);
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = NO_DAY;
  server.finishDay = kToday;
  server.finished = true;

  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_TRUE(merged.finished);
  EXPECT_TRUE(merged.book.finished);
  EXPECT_EQ(kToday, merged.book.finishDay);
  EXPECT_EQ(kToday - 5, merged.book.firstDay);
  EXPECT_EQ(1200u, merged.book.seconds);  // no rows: time stays local
  EXPECT_TRUE(merged.showSessions);

  // Not finished on either side.
  server.finished = false;
  server.finishDay = NO_DAY;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_FALSE(merged.finished);
}

TEST_F(StatsMergeTest, WeeksAreSummedNotMaxed) {
  const int32_t monday = kToday - StatsMath::weekday(kToday);
  StatsCache::Book local = localBook(kDoc, true, monday - 14, monday - 7, 1200, 0, 2);
  local.newestWeek = monday - 7;
  local.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 600;  // last week
  local.weekSeconds[StatsCache::BOOK_WEEKS - 2] = 300;  // the week before

  // Same newest week: 600 + 300.
  StatsMerge::OtherWeeks same;
  same.newestWeek = monday - 7;
  same.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 300;
  StatsMerge::ServerBook server{};
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, &same, merged);
  EXPECT_EQ(monday - 7, merged.book.newestWeek);
  EXPECT_EQ(900u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
  EXPECT_EQ(300u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 2]);

  // A newer week on the other device moves the local weeks back one slot.
  StatsMerge::OtherWeeks newer;
  newer.newestWeek = monday;
  newer.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 1200;
  newer.weekSeconds[StatsCache::BOOK_WEEKS - 2] = 100;  // last week
  StatsMerge::mergeBook(local, &server, &newer, merged);
  EXPECT_EQ(monday, merged.book.newestWeek);
  EXPECT_EQ(1200u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
  EXPECT_EQ(700u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 2]);
  EXPECT_EQ(300u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 3]);

  // An older other-device week lands at its aligned slot; one outside the window is dropped.
  StatsMerge::OtherWeeks older;
  older.newestWeek = monday - 14;
  older.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 50;
  older.weekSeconds[0] = 70;  // 21 weeks before the local newest: outside the window
  StatsMerge::mergeBook(local, &server, &older, merged);
  EXPECT_EQ(monday - 7, merged.book.newestWeek);
  EXPECT_EQ(600u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
  EXPECT_EQ(350u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 2]);
  EXPECT_EQ(0u, merged.book.weekSeconds[0]);

  // A book without local weeks takes the other device's.
  StatsMerge::mergeBook(localBook(kDoc, true, NO_DAY, NO_DAY, 0, 0, 0), &server, &newer, merged);
  EXPECT_EQ(monday, merged.book.newestWeek);
  EXPECT_EQ(1200u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
}

TEST_F(StatsMergeTest, PagesAreSummedWithTheirSeconds) {
  StatsCache::Book local = localBook(kDoc, false, kToday - 5, NO_DAY, 600, 0, 2);
  local.pages = 20;
  local.pagedSeconds = 500;
  StatsMerge::ServerBook server{};
  server.hasRows = true;
  server.sessions = 1;
  server.seconds = 400;
  server.pages = 30;
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(50u, merged.book.pages);
  EXPECT_EQ(900u, merged.book.pagedSeconds);

  server.pages = 0;  // rows without pages add no paged seconds
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(20u, merged.book.pages);
  EXPECT_EQ(500u, merged.book.pagedSeconds);
}

TEST_F(StatsMergeTest, SingleDocumentOverloadMatchesEitherCase) {
  const int32_t monday = kToday - StatsMath::weekday(kToday);
  const auto summary = summaryOf({kOther, kOther2});
  g_records = {device(kOther, {row("ABCD", 3, 900, 4, monday, {100, 200})}),
               device(kOther2, {row("abcd", 1, 100, 1, monday - 7, {50}), row("zzzz", 9, 9)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  StatsMerge::ServerBook entry{};
  StatsMerge::OtherWeeks weeks;
  bool found = false;
  ASSERT_TRUE(StatsMerge::addOtherDevices("aBcD", devicesOf(summary, *scratch), entry, weeks, found));
  EXPECT_TRUE(found);
  EXPECT_TRUE(entry.hasRows);
  EXPECT_EQ(1000u, entry.seconds);
  EXPECT_EQ(4u, entry.sessions);
  EXPECT_EQ(5u, entry.pages);
  EXPECT_EQ(monday, weeks.newestWeek);
  EXPECT_EQ(200u, weeks.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
  EXPECT_EQ(150u, weeks.weekSeconds[StatsCache::BOOK_WEEKS - 2]);

  found = false;
  StatsMerge::ServerBook none{};
  StatsMerge::OtherWeeks noWeeks;
  ASSERT_TRUE(StatsMerge::addOtherDevices("nope", devicesOf(summary, *scratch), none, noWeeks, found));
  EXPECT_FALSE(found);
  EXPECT_FALSE(none.hasRows);
}

// ---- Screen rules ----

TEST_F(StatsMergeTest, NoClockShowsMergedTimeWithoutDates) {
  const StatsCache::Book local = localBook(kDoc, true, NO_DAY, NO_DAY, 0, 1800, 2);
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = kToday - 3;
  server.finishDay = kToday;
  server.finished = true;
  server.sessions = 1;
  server.seconds = 1800;
  server.hasRows = true;
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);

  rsf::ListRow row{};
  StatsMerge::makeListRow(merged, 0, false, row);
  EXPECT_STREQ("1h 00m", row.detail);
  rsf::BookStatsRows rows;
  StatsMerge::buildBookStats(merged, false, rows);
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_STARTED)));
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_FINISHED)));
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_DAYS_TO_FINISH)));
  EXPECT_STREQ("1h 00m", valueOf(rows, tr(STR_RS_READING_TIME)));
  EXPECT_TRUE(hasRow(rows, tr(STR_RS_SESSIONS)));  // every device's sessions are counted

  // With a clock the same book is dated by the server.
  StatsMerge::makeListRow(merged, 0, true, row);
  EXPECT_NE(nullptr, strstr(row.detail, "1h 00m"));
  EXPECT_NE(nullptr, strstr(row.detail, "3 days"));
}

TEST_F(StatsMergeTest, ServerOnlyBookTakesTheRows) {
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = kToday - 3;
  server.finishDay = kToday;
  server.finished = true;
  StatsMerge::MergedBook merged;
  StatsMerge::serverOnlyBook(server, nullptr, merged);
  EXPECT_TRUE(merged.finished);
  EXPECT_FALSE(merged.showTime);

  rsf::ListRow row{};
  StatsMerge::makeListRow(merged, StatsMerge::SERVER_ROW, false, row);
  EXPECT_STREQ(kDoc, row.title);  // the server sends no title
  EXPECT_STREQ("", row.detail);
  StatsMerge::makeListRow(merged, StatsMerge::SERVER_ROW, true, row);
  EXPECT_EQ(nullptr, strstr(row.detail, "0m"));
  EXPECT_NE(nullptr, strstr(row.detail, "3 days"));

  rsf::BookStatsRows rows;
  StatsMerge::buildBookStats(merged, true, rows);
  EXPECT_TRUE(hasRow(rows, tr(STR_RS_FINISHED)));
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_READING_TIME)));
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_SESSIONS)));
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_AVG_SESSION)));
}

TEST_F(StatsMergeTest, ServerOnlyBookShowsTimeAndSessionsWithRows) {
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = kToday - 3;
  server.finishDay = kToday;
  server.finished = true;
  server.hasRows = true;
  server.sessions = 4;
  server.seconds = 3600;
  server.pages = 40;
  StatsMerge::OtherWeeks weeks;
  weeks.newestWeek = kToday - StatsMath::weekday(kToday);
  weeks.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 3600;
  StatsMerge::MergedBook merged;
  StatsMerge::serverOnlyBook(server, &weeks, merged);
  EXPECT_TRUE(merged.showTime);
  EXPECT_TRUE(merged.showSessions);
  EXPECT_EQ(4u, merged.book.sessions);
  EXPECT_EQ(3600u, merged.book.seconds);
  EXPECT_EQ(40u, merged.book.pages);
  EXPECT_EQ(3600u, merged.book.pagedSeconds);
  EXPECT_EQ(weeks.newestWeek, merged.book.newestWeek);
  EXPECT_EQ(3600u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);

  rsf::BookStatsRows rows;
  StatsMerge::buildBookStats(merged, true, rows);
  EXPECT_STREQ("1h 00m", valueOf(rows, tr(STR_RS_READING_TIME)));
  EXPECT_TRUE(hasRow(rows, tr(STR_RS_SESSIONS)));
}

TEST_F(StatsMergeTest, LocalOnlyBookKeepsEveryRow) {
  const StatsCache::Book local = localBook(kDoc, true, kToday - 3, kToday, 1200, 0, 2);
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, nullptr, nullptr, merged);
  rsf::BookStatsRows mergedRows;
  StatsMerge::buildBookStats(merged, true, mergedRows);
  rsf::BookStatsRows localRows;
  rsf::buildBookStats(local, true, localRows);
  ASSERT_EQ(localRows.count, mergedRows.count);
  for (uint8_t i = 0; i < localRows.count; i++) {
    EXPECT_STREQ(localRows.rows[i].label, mergedRows.rows[i].label);
    EXPECT_STREQ(localRows.rows[i].value, mergedRows.rows[i].value);
  }
}

}  // namespace
