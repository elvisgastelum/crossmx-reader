#include <ArduinoJson.h>
#include <HalStorage.h>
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
#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "StatsMerge.h"
#include "StatsParsers.h"
#include "StatsSource.h"

// Local stats merged with the server cache: this device plus each other device's book rows once,
// the finished rule, the larger chart week, and the no-clock screen rules.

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
                             const uint32_t pages = 0) {
  statsParsers::DeviceBook b{};
  snprintf(b.document, sizeof(b.document), "%s", document);
  b.sessions = sessions;
  b.seconds = seconds;
  b.pages = pages;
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

// A ServerBooks holding these documents (open books), as addActivity would leave it.
std::unique_ptr<StatsMerge::ServerBooks> serverWith(std::initializer_list<const char*> documents) {
  auto activity = std::make_unique<statsParsers::Activity>();
  for (const char* doc : documents)
    activity->books[activity->bookCount++] = activityBook(doc, 5000, kToday - 9, NO_DAY);
  activity->booksTotal = activity->bookCount;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  StatsMerge::addActivity(*server, *activity);
  return server;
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

TEST_F(StatsMergeTest, ServerBooksFollowTheFinishedRule) {
  auto activity = std::make_unique<statsParsers::Activity>();
  activity->books[0] = activityBook("aaaa", 9700, kToday - 9, NO_DAY);
  activity->books[1] = activityBook("BBBB", 9800, kToday - 9, kToday - 2);
  activity->books[2] = activityBook("cccc", 9700, kToday - 9, kToday - 1);  // a manual status or a device's finish date
  activity->books[3] = activityBook("dddd", 9800, kToday - 9, NO_DAY);
  activity->bookCount = 4;
  activity->booksTotal = 4;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addActivity(*server, *activity));

  ASSERT_EQ(4u, server->count);
  EXPECT_FALSE(server->books[0].finished);
  EXPECT_EQ(NO_DAY, server->books[0].finishDay);
  EXPECT_TRUE(server->books[1].finished);
  EXPECT_EQ(kToday - 2, server->books[1].finishDay);
  EXPECT_EQ(kToday - 9, server->books[1].firstDay);
  EXPECT_TRUE(server->books[2].finished);
  EXPECT_EQ(kToday - 1, server->books[2].finishDay);
  EXPECT_TRUE(server->books[3].finished);
  EXPECT_EQ(NO_DAY, server->books[3].finishDay);
  EXPECT_EQ(&server->books[1], StatsMerge::find(*server, "bbbb"));  // either case
}

TEST_F(StatsMergeTest, ServerFinishDayWinsWhenKnown) {
  const StatsCache::Book local = localBook(kDoc, true, kToday - 5, kToday - 1, 600, 0, 2);
  StatsMerge::ServerBook server{};
  server.firstDay = NO_DAY;
  server.finishDay = kToday - 3;
  server.finished = true;
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(kToday - 3, merged.book.finishDay);

  server.finishDay = NO_DAY;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_TRUE(merged.finished);
  EXPECT_EQ(kToday - 1, merged.book.finishDay);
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

std::string logLine(const char digit, const int toBp) {
  char out[160];
  const long long start = SessionLogReader::MIN_DATED_START + int64_t{kToday - 1} * kDaySeconds;
  snprintf(out, sizeof(out), "{\"doc\":\"%s\",\"start\":%lld,\"secs\":600,\"tz\":0,\"to\":%d,\"title\":\"Dune\"}\n",
           std::string(32, digit).c_str(), start, toBp);
  return out;
}

TEST_F(StatsMergeTest, ForEachFinishedVisitsEveryFinishedBookOnce) {
  fake::reset();
  // Finished here; open here and finished on the server; open on both sides.
  fake::add(SessionLogReader::LOG_PATH, logLine('a', 9900) + logLine('b', 4000) + logLine('c', 4000));
  ASSERT_NE(StatsCache::UpdateResult::FAILED, StatsCache::update());
  auto activity = std::make_unique<statsParsers::Activity>();
  const auto doc = [](const char digit) { return std::string(32, digit); };
  activity->books[0] = activityBook(doc('B').c_str(), StatsMath::FINISHED_BP, kToday - 9, kToday - 2);
  activity->books[1] = activityBook(doc('c').c_str(), 5000, kToday - 9, NO_DAY);
  activity->books[2] = activityBook(doc('d').c_str(), StatsMath::FINISHED_BP, kToday - 9, kToday - 2);
  activity->bookCount = 3;
  activity->booksTotal = 3;
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::addActivity(*server, *activity));

  using Seen = std::vector<uint32_t>;
  const StatsMerge::FinishedVisitor visit = [](const StatsMerge::MergedBook& book, const uint32_t index, void* seen) {
    EXPECT_TRUE(book.finished);
    static_cast<Seen*>(seen)->push_back(index);
  };
  Seen merged;
  EXPECT_TRUE(StatsMerge::forEachFinished(server.get(), visit, &merged));
  EXPECT_EQ((Seen{0, 1, StatsMerge::SERVER_ROW | 2}), merged);
  EXPECT_EQ(1u, StatsMerge::serverOnlyFinished(*server));

  Seen local;
  EXPECT_TRUE(StatsMerge::forEachFinished(nullptr, visit, &local));
  EXPECT_EQ(Seen{0}, local);
  fake::reset();
  EXPECT_FALSE(StatsMerge::forEachFinished(server.get(), visit, &local));
}

TEST_F(StatsMergeTest, NoServerCacheMeansNoServerBooks) {
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  EXPECT_FALSE(StatsMerge::loadServerBooks(*server));
  EXPECT_EQ(0u, server->count);
  StatsMerge::ServerBook entry;
  std::unique_ptr<statsParsers::BookActivity> days;
  bool found = true;
  EXPECT_FALSE(StatsMerge::loadServerBook(kDoc, entry, found, days));
  EXPECT_FALSE(found);
  EXPECT_EQ(nullptr, days.get());
}

// ---- Other devices' rows ----

TEST_F(StatsMergeTest, OtherDeviceRowsAreAddedOnceToTheLocalBook) {
  const auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc});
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
  auto server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  EXPECT_FALSE(server->books[0].hasRows);
  EXPECT_EQ(0u, server->books[0].seconds);
}

TEST_F(StatsMergeTest, SharedSessionIdRowsAreNeverAdded) {
  const auto summary = summaryOf({KOReaderSyncClient::DEVICE_ID, kOther});
  g_records = {device(KOReaderSyncClient::DEVICE_ID, {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  EXPECT_FALSE(server->books[0].hasRows);
  EXPECT_EQ(0u, server->books[0].seconds);
}

TEST_F(StatsMergeTest, UnlistedDeviceAndSecondRecordOfADeviceAreSkipped) {
  const auto summary = summaryOf({kOther});
  g_records = {device("UNLISTED", {row(kDoc, 1, 100)}), device(kOther, {row(kDoc, 3, 900)}),
               device("x4device01", {row(kDoc, 3, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(1u, server->count);
  EXPECT_EQ(900u, server->books[0].seconds);
  EXPECT_EQ(3u, server->books[0].sessions);
}

TEST_F(StatsMergeTest, TwoOtherDevicesAreBothAdded) {
  const auto summary = summaryOf({kOther, kOther2});
  g_records = {device(kOther, {row(kDoc, 3, 900, 10)}), device(kOther2, {row(kDoc, 1, 100, 5), row("bbbb", 2, 50)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc, "bbbb"});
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
  auto server = serverWith({kDoc});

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
  snprintf(entry.document, sizeof(entry.document), "%s", kDoc);
  EXPECT_FALSE(StatsMerge::addOtherDevices(devices, entry));
  EXPECT_FALSE(entry.hasRows);
}

TEST_F(StatsMergeTest, RowsOfABookTheActivityLacksAddNothing) {
  auto server = serverWith({"aaaa"});
  const auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row("aaaa", 2, 60), row("bbbb", 4, 120)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(1u, server->count);  // no entry for bbbb
  EXPECT_EQ(60u, server->books[0].seconds);
  EXPECT_EQ(nullptr, StatsMerge::find(*server, "bbbb"));

  // The single-book overload takes the rows of its own document only; an entry whose book the
  // activity lacks is never filled (loadServerBook passes it only when found) and the return value
  // is the list's.
  StatsMerge::ServerBook entry{};
  snprintf(entry.document, sizeof(entry.document), "%s", "aaaa");
  EXPECT_TRUE(StatsMerge::addOtherDevices(devicesOf(summary, *scratch), entry));
  EXPECT_EQ(60u, entry.seconds);
  StatsMerge::ServerBook other{};
  snprintf(other.document, sizeof(other.document), "%s", "cccc");
  EXPECT_TRUE(StatsMerge::addOtherDevices(devicesOf(summary, *scratch), other));
  EXPECT_FALSE(other.hasRows);
  EXPECT_EQ(0u, other.seconds);
}

TEST_F(StatsMergeTest, PagedSecondsCountOnlyRowsWithPages) {
  const auto summary = summaryOf({kOther, kOther2});
  g_records = {device(kOther, {row(kDoc, 1, 400, 30)}), device(kOther2, {row(kDoc, 1, 3600, 0)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));

  StatsCache::Book local = localBook(kDoc, false, kToday - 5, NO_DAY, 600, 0, 2);
  local.pages = 20;
  local.pagedSeconds = 500;
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, StatsMerge::find(*server, kDoc), nullptr, merged);
  EXPECT_EQ(50u, merged.book.pages);
  EXPECT_EQ(900u, merged.book.pagedSeconds);
  EXPECT_EQ(4600u, merged.book.seconds);
}

TEST_F(StatsMergeTest, FinishedRuleIsUnchanged) {
  // Other devices' rows alone never finish a book.
  const auto summary = summaryOf({kOther});
  g_records = {device(kOther, {row(kDoc, 9, 9000, 900)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  ASSERT_EQ(1u, server->count);
  const StatsCache::Book open = localBook(kDoc, false, kToday - 5, NO_DAY, 600, 0, 2);
  EXPECT_FALSE(StatsMerge::claimLocal(*server, open));
  EXPECT_EQ(0u, StatsMerge::serverOnlyFinished(*server));
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(open, StatsMerge::find(*server, kDoc), nullptr, merged);
  EXPECT_FALSE(merged.finished);

  // A finished activity book finishes it; so does a local finish.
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

TEST_F(StatsMergeTest, ChartKeepsTheLargerWeek) {
  const int32_t monday = kToday - StatsMath::weekday(kToday);
  StatsCache::Book local = localBook(kDoc, true, monday - 14, monday - 7, 1200, 0, 2);
  local.newestWeek = monday - 7;
  local.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 600;  // last week
  local.weekSeconds[StatsCache::BOOK_WEEKS - 2] = 300;  // the week before
  auto record = std::make_unique<statsParsers::BookActivity>();
  record->days[0] = statsParsers::BookDay{monday - 7, 1, 0, 900, 0, 0};  // last week, more than local
  record->dayCount = 1;

  StatsMerge::ServerBook server{};
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, record.get(), merged);
  EXPECT_EQ(monday - 7, merged.book.newestWeek);
  EXPECT_EQ(900u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);  // not 1500
  EXPECT_EQ(300u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 2]);
}

TEST_F(StatsMergeTest, ChartMovesToTheNewestServerWeek) {
  const int32_t monday = kToday - StatsMath::weekday(kToday);
  StatsCache::Book local = localBook(kDoc, true, monday - 14, monday - 7, 1200, 0, 2);
  local.newestWeek = monday - 7;
  local.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 900;  // last week
  local.weekSeconds[StatsCache::BOOK_WEEKS - 2] = 300;  // the week before
  auto record = std::make_unique<statsParsers::BookActivity>();
  record->days[0] = statsParsers::BookDay{monday - 7, 1, 0, 600, 0, 0};  // less than local
  record->days[1] = statsParsers::BookDay{monday + 1, 1, 0, 1200, 0, 0};
  record->days[2] = statsParsers::BookDay{monday + 2, 1, 0, 300, 0, 0};
  record->dayCount = 3;

  StatsMerge::ServerBook server{};
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, record.get(), merged);
  EXPECT_EQ(monday, merged.book.newestWeek);
  EXPECT_EQ(1500u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
  EXPECT_EQ(900u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 2]);
  EXPECT_EQ(300u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 3]);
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
  server.pagedSeconds = 400;
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(50u, merged.book.pages);
  EXPECT_EQ(900u, merged.book.pagedSeconds);

  server.pages = 0;  // rows without pages add no paged seconds
  server.pagedSeconds = 0;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(20u, merged.book.pages);
  EXPECT_EQ(500u, merged.book.pagedSeconds);
}

TEST_F(StatsMergeTest, SingleDocumentOverloadMatchesEitherCase) {
  const auto summary = summaryOf({kOther, kOther2});
  g_records = {device(kOther, {row("ABCD", 3, 900, 4)}), device(kOther2, {row("abcd", 1, 100, 1), row("zzzz", 9, 9)})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  StatsMerge::ServerBook entry{};
  snprintf(entry.document, sizeof(entry.document), "%s", "aBcD");
  ASSERT_TRUE(StatsMerge::addOtherDevices(devicesOf(summary, *scratch), entry));
  EXPECT_TRUE(entry.hasRows);
  EXPECT_EQ(1000u, entry.seconds);
  EXPECT_EQ(4u, entry.sessions);
  EXPECT_EQ(5u, entry.pages);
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
  EXPECT_STREQ("--", valueOf(rows, tr(STR_RS_STARTED)));
  EXPECT_STREQ("--", valueOf(rows, tr(STR_RS_FINISHED)));
  EXPECT_STREQ("--", valueOf(rows, tr(STR_RS_DAYS_TO_FINISH)));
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
  StatsMerge::serverOnlyBook(server, merged);
  EXPECT_TRUE(merged.finished);
  EXPECT_FALSE(merged.showTime);

  rsf::ListRow row{};
  StatsMerge::makeListRow(merged, StatsMerge::SERVER_ROW, false, row);
  EXPECT_STREQ("Untitled book", row.title);  // no row, so no title: never the hash
  EXPECT_STREQ("", merged.author);
  EXPECT_STREQ("", row.detail);
  StatsMerge::makeListRow(merged, StatsMerge::SERVER_ROW, true, row);
  EXPECT_EQ(nullptr, strstr(row.detail, "0m"));
  EXPECT_NE(nullptr, strstr(row.detail, "3 days"));

  rsf::BookStatsRows rows;
  StatsMerge::buildBookStats(merged, true, rows);
  EXPECT_TRUE(hasRow(rows, tr(STR_RS_FINISHED)));
  EXPECT_STREQ("--", valueOf(rows, tr(STR_RS_READING_TIME)));
  EXPECT_STREQ("--", valueOf(rows, tr(STR_RS_SESSIONS)));
  EXPECT_STREQ("--", valueOf(rows, tr(STR_RS_AVG_SESSION)));
  EXPECT_EQ(6, rows.count);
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
  server.pagedSeconds = 3600;
  StatsMerge::MergedBook merged;
  StatsMerge::serverOnlyBook(server, merged);
  EXPECT_TRUE(merged.showTime);
  EXPECT_TRUE(merged.showSessions);
  EXPECT_EQ(4u, merged.book.sessions);
  EXPECT_EQ(3600u, merged.book.seconds);
  EXPECT_EQ(40u, merged.book.pages);
  EXPECT_EQ(3600u, merged.book.pagedSeconds);
  EXPECT_EQ(NO_DAY, merged.book.newestWeek);  // the rows carry no weeks

  rsf::BookStatsRows rows;
  StatsMerge::buildBookStats(merged, true, rows);
  EXPECT_STREQ("1h 00m", valueOf(rows, tr(STR_RS_READING_TIME)));
  EXPECT_TRUE(hasRow(rows, tr(STR_RS_SESSIONS)));
}

// A row with metadata, as the parser fills it.
statsParsers::DeviceBook titled(const char* document, const char* title, const char* author) {
  statsParsers::DeviceBook b = row(document, 1, 60);
  snprintf(b.title, sizeof(b.title), "%s", title);
  snprintf(b.author, sizeof(b.author), "%s", author);
  return b;
}

TEST_F(StatsMergeTest, ServerOnlyBookTakesTheFirstKnownTitleAndAuthor) {
  const auto summary = summaryOf({kOther, kOther2});
  g_records = {device(kOther, {titled(kDoc, "", "")}), device(kOther2, {titled(kDoc, "Botchan", "Natsume Soseki")})};
  auto scratch = std::make_unique<statsParsers::DeviceBooks>();
  auto server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  StatsMerge::MergedBook merged;
  StatsMerge::serverOnlyBook(server->books[0], merged);
  EXPECT_STREQ("Botchan", merged.book.title);
  EXPECT_STREQ("Natsume Soseki", merged.author);
  rsf::ListRow listRow{};
  StatsMerge::makeListRow(merged, StatsMerge::SERVER_ROW, true, listRow);
  EXPECT_STREQ("Botchan", listRow.title);

  // A later device's title does not replace the first one.
  g_records = {device(kOther, {titled(kDoc, "Kokoro", "")}), device(kOther2, {titled(kDoc, "Botchan", "")})};
  server = serverWith({kDoc});
  ASSERT_TRUE(StatsMerge::addOtherDevices(*server, devicesOf(summary, *scratch)));
  EXPECT_STREQ("Kokoro", server->books[0].title);
}

TEST_F(StatsMergeTest, LocalTitleWinsOverTheServerTitle) {
  StatsMerge::ServerBook server{};
  snprintf(server.title, sizeof(server.title), "Server title");
  snprintf(server.author, sizeof(server.author), "Frank Herbert");
  StatsCache::Book local = localBook(kDoc, true, kToday - 3, kToday, 1200, 0, 2);
  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_STREQ("Dune", merged.book.title);
  EXPECT_STREQ("Frank Herbert", merged.author);
  local.title[0] = '\0';
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_STREQ("Server title", merged.book.title);
  StatsMerge::mergeBook(local, nullptr, nullptr, merged);
  EXPECT_STREQ("", merged.book.title);
  EXPECT_STREQ("", merged.author);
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
