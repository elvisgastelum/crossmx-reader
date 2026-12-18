#include <ArduinoJson.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "FinishedBooksRows.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "StatsMerge.h"
#include "StatsParsers.h"

// Local stats merged with the server cache: no double count of this device, the 100% rule,
// undated sessions in local totals only, and the no-clock screen rules.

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

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name, std::ios::binary);
  std::ostringstream body;
  body << in.rdbuf();
  return body.str();
}

// A local cache Summary with the given reading days (ascending).
std::unique_ptr<StatsCache::Summary> localWith(std::initializer_list<int32_t> days) {
  auto summary = std::make_unique<StatsCache::Summary>();
  for (const int32_t d : days) {
    summary->days[summary->dayCount] = static_cast<uint16_t>(d);
    summary->daySeconds[summary->dayCount] = 600;
    summary->dayCount++;
  }
  summary->readingDays = summary->dayCount;
  summary->sessions = summary->dayCount;
  return summary;
}

void setServerDay(statsParsers::Overview& overview, const int32_t day) {
  const uint32_t back = static_cast<uint32_t>(overview.anchorDay - day);
  overview.history[back / 8] |= static_cast<uint8_t>(1u << (back % 8));
}

statsParsers::Overview overviewAt(const int32_t anchor) {
  statsParsers::Overview overview{};
  overview.anchorDay = anchor;
  overview.days = statsParsers::MAX_OVERVIEW_DAYS;
  overview.historyBytes = statsParsers::OVERVIEW_HISTORY_BYTES;
  return overview;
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

class StatsMergeTest : public ::testing::Test {
 protected:
  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    I18N.setLanguage(Language::EN);
  }
};

// ---- Reading Rhythm ----

TEST_F(StatsMergeTest, RhythmBucketsIncludeTheX4Snapshot) {
  // The server sums every device's counters/global snapshot: here the X4 fixture and this
  // device's last upload. This device read one more evening session since that Refresh.
  JsonDocument x4;
  ASSERT_FALSE(deserializeJson(x4, fixture("put/counters_global_x4.json")));
  const uint32_t uploaded[4] = {0, 0, 1800, 0};
  statsParsers::Summary summary{};
  for (size_t i = 0; i < 4; i++) summary.tod[i] = x4["tod"][i].as<uint32_t>() + uploaded[i];
  for (size_t i = 0; i < 7; i++) summary.dow[i] = x4["dow"][i].as<uint32_t>();
  summary.dow[3] += 1800;
  const statsParsers::Overview overview = overviewAt(kToday);

  auto local = localWith({kToday});
  StatsMath::ScreenDays days;
  days.tod[StatsMath::EVENING] = 1800 + 900;
  days.dow[3] = 1800 + 900;
  uint32_t readingDays = 0;
  EXPECT_EQ(StatsMerge::Scope::ALL_DEVICES,
            StatsMerge::mergeRhythm(*local, kToday, &summary, &overview, days, readingDays));

  // X4 morning and afternoon come in; evening is this device's newer local figure, not a sum.
  EXPECT_EQ(600u, days.tod[StatsMath::MORNING]);
  EXPECT_EQ(1200u, days.tod[StatsMath::AFTERNOON]);
  EXPECT_EQ(2700u, days.tod[StatsMath::EVENING]);
  EXPECT_EQ(0u, days.tod[StatsMath::NIGHT]);
  EXPECT_EQ(600u, days.dow[5]);
  EXPECT_EQ(1500u, days.dow[6]);
  EXPECT_EQ(2700u, days.dow[3]);
}

TEST_F(StatsMergeTest, RhythmNeverCountsThisDeviceTwice) {
  // Only this device uploaded: the server holds exactly the local figures.
  auto local = localWith({kToday - 2, kToday - 1, kToday});
  StatsMath::ScreenDays days;
  days.tod[StatsMath::MORNING] = 1800;
  days.dow[3] = 1800;
  days.currentStreak = 3;
  days.longestStreak = 3;
  statsParsers::Summary summary{};
  summary.tod[StatsMath::MORNING] = 1800;
  summary.dow[3] = 1800;
  statsParsers::Overview overview = overviewAt(kToday);
  for (int32_t d = kToday - 2; d <= kToday; d++) setServerDay(overview, d);
  overview.readingDays = 3;
  overview.currentStreak = 3;
  overview.longestStreak = 3;

  uint32_t readingDays = 0;
  StatsMerge::mergeRhythm(*local, kToday, &summary, &overview, days, readingDays);
  EXPECT_EQ(1800u, days.tod[StatsMath::MORNING]);
  EXPECT_EQ(1800u, days.dow[3]);
  EXPECT_EQ(3u, days.currentStreak);
  EXPECT_EQ(3u, days.longestStreak);
  EXPECT_EQ(3u, readingDays);
}

TEST_F(StatsMergeTest, RhythmJoinsServerDaysIntoStreaksAndCalendar) {
  // This device read three and two days ago; another device read yesterday and today.
  auto local = localWith({kToday - 3, kToday - 2});
  StatsMath::ScreenDays days;
  days.longestStreak = 2;
  statsParsers::Summary summary{};
  statsParsers::Overview overview = overviewAt(kToday);
  setServerDay(overview, kToday - 1);
  setServerDay(overview, kToday);
  overview.readingDays = 2;
  overview.currentStreak = 2;
  overview.longestStreak = 2;

  uint32_t readingDays = 0;
  StatsMerge::mergeRhythm(*local, kToday, &summary, &overview, days, readingDays);
  EXPECT_EQ(4u, days.currentStreak);
  EXPECT_EQ(4u, days.longestStreak);
  EXPECT_EQ(4u, readingDays);
  const int8_t todayCell = static_cast<int8_t>(StatsMath::CALENDAR_DAYS - 7 + StatsMath::weekday(kToday));
  EXPECT_EQ(1, days.calendar[todayCell]);
  EXPECT_EQ(1, days.calendar[todayCell - 1]);
  EXPECT_EQ(0, days.calendar[todayCell - 4]);
}

TEST_F(StatsMergeTest, RhythmKeepsTheServerLongestStreakBeyondItsWindow) {
  auto local = localWith({kToday});
  StatsMath::ScreenDays days;
  days.currentStreak = 1;
  days.longestStreak = 1;
  statsParsers::Summary summary{};
  statsParsers::Overview overview = overviewAt(kToday - 1);
  overview.readingDays = 400;
  overview.currentStreak = 9;  // ended yesterday by the server's day: not today's run
  overview.longestStreak = 30;

  uint32_t readingDays = 0;
  StatsMerge::mergeRhythm(*local, kToday, &summary, &overview, days, readingDays);
  EXPECT_EQ(1u, days.currentStreak);
  EXPECT_EQ(30u, days.longestStreak);
  EXPECT_EQ(400u, readingDays);
}

TEST_F(StatsMergeTest, RhythmWithAMissingSectionStaysLocal) {
  auto local = localWith({kToday});
  statsParsers::Summary summary{};
  summary.tod[StatsMath::MORNING] = 5000;
  const statsParsers::Overview overview = overviewAt(kToday);
  StatsMath::ScreenDays days;
  days.tod[StatsMath::EVENING] = 600;
  uint32_t readingDays = 0;

  EXPECT_EQ(StatsMerge::Scope::THIS_DEVICE,
            StatsMerge::mergeRhythm(*local, kToday, &summary, nullptr, days, readingDays));
  EXPECT_EQ(StatsMerge::Scope::THIS_DEVICE,
            StatsMerge::mergeRhythm(*local, kToday, nullptr, &overview, days, readingDays));
  EXPECT_EQ(0u, days.tod[StatsMath::MORNING]);
  EXPECT_EQ(600u, days.tod[StatsMath::EVENING]);
  EXPECT_EQ(1u, readingDays);
}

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

  // A per-book record merges into the same entry and brings its time.
  auto record = std::make_unique<statsParsers::BookActivity>();
  record->book = activityBook("bbbb", StatsMath::FINISHED_BP, NO_DAY, NO_DAY);
  record->totalSeconds = 7200;
  StatsMerge::addBookActivity(*server, *record);
  ASSERT_EQ(2u, server->count);
  EXPECT_TRUE(server->books[1].hasSeconds);
  EXPECT_EQ(7200u, server->books[1].seconds);
  EXPECT_EQ(kToday - 2, server->books[1].finishDay);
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
  bool found = true;
  std::unique_ptr<statsParsers::BookActivity> days;
  EXPECT_FALSE(StatsMerge::loadServerBook(kDoc, entry, found, days));
  EXPECT_FALSE(found);
  EXPECT_EQ(nullptr, days);
}

TEST_F(StatsMergeTest, BookTimeNeverCountsThisDeviceTwice) {
  // The server's time is this device's dated time alone: the merge keeps the local total.
  const StatsCache::Book local = localBook(kDoc, true, kToday - 5, kToday, 3000, 0, 4);
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = kToday - 5;
  server.finishDay = kToday;
  server.finished = true;
  server.seconds = 3000;
  server.hasSeconds = true;

  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(3000u, merged.book.seconds);
  EXPECT_TRUE(merged.showSessions);
  EXPECT_EQ(4u, merged.book.sessions);
}

TEST_F(StatsMergeTest, UndatedLocalTimeAddsToTheServerTime) {
  // An X4 book: 600 s from sessions before 2000 (never uploaded), 1200 s dated and uploaded,
  // and another device read 1800 s more. The server holds 1200 + 1800.
  const StatsCache::Book local = localBook(kDoc, true, kToday - 5, NO_DAY, 1200, 600, 3);
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = kToday - 7;
  server.finishDay = kToday - 1;
  server.finished = true;
  server.seconds = 3000;
  server.hasSeconds = true;

  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_EQ(3600u, merged.book.seconds);
  EXPECT_FALSE(merged.showSessions);
  // The undated local finish gets the server's date, and the start is the earlier one.
  EXPECT_EQ(kToday - 1, merged.book.finishDay);
  EXPECT_EQ(kToday - 7, merged.book.firstDay);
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
  EXPECT_EQ(1200u, merged.book.seconds);  // no per-book record: time stays local
  EXPECT_TRUE(merged.showSessions);

  // Not finished on either side.
  server.finished = false;
  server.finishDay = NO_DAY;
  StatsMerge::mergeBook(local, &server, nullptr, merged);
  EXPECT_FALSE(merged.finished);
}

TEST_F(StatsMergeTest, WeeksTakeTheLargerFigureAndMoveToTheNewestWeek) {
  const int32_t monday = kToday - StatsMath::weekday(kToday);
  StatsCache::Book local = localBook(kDoc, true, monday - 14, monday - 7, 1200, 0, 2);
  local.newestWeek = monday - 7;
  local.weekSeconds[StatsCache::BOOK_WEEKS - 1] = 900;  // last week
  local.weekSeconds[StatsCache::BOOK_WEEKS - 2] = 300;  // the week before
  auto record = std::make_unique<statsParsers::BookActivity>();
  record->days[0] = statsParsers::BookDay{monday - 7, 1, 0, 600, 0, 0};  // last week, less than local
  record->days[1] = statsParsers::BookDay{monday + 1, 1, 0, 1200, 0, 0};
  record->days[2] = statsParsers::BookDay{monday + 2, 1, 0, 300, 0, 0};
  record->dayCount = 3;

  StatsMerge::MergedBook merged;
  StatsMerge::mergeBook(local, nullptr, nullptr, merged);
  EXPECT_EQ(monday - 7, merged.book.newestWeek);
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = NO_DAY;
  server.finishDay = NO_DAY;
  StatsMerge::mergeBook(local, &server, record.get(), merged);
  EXPECT_EQ(monday, merged.book.newestWeek);
  EXPECT_EQ(1500u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 1]);
  EXPECT_EQ(900u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 2]);
  EXPECT_EQ(300u, merged.book.weekSeconds[StatsCache::BOOK_WEEKS - 3]);
}

// ---- Screen rules ----

TEST_F(StatsMergeTest, NoClockShowsMergedTimeWithoutDates) {
  const StatsCache::Book local = localBook(kDoc, true, NO_DAY, NO_DAY, 0, 1800, 2);
  StatsMerge::ServerBook server{};
  snprintf(server.document, sizeof(server.document), "%s", kDoc);
  server.firstDay = kToday - 3;
  server.finishDay = kToday;
  server.finished = true;
  server.seconds = 1800;
  server.hasSeconds = true;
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
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_SESSIONS)));  // two sessions cannot hold another device's time
  EXPECT_FALSE(hasRow(rows, tr(STR_RS_AVG_SESSION)));

  // With a clock the same book is dated by the server.
  StatsMerge::makeListRow(merged, 0, true, row);
  EXPECT_NE(nullptr, strstr(row.detail, "1h 00m"));
  EXPECT_NE(nullptr, strstr(row.detail, "3 days"));
}

TEST_F(StatsMergeTest, ServerOnlyBookLeavesOutWhatItDoesNotKnow) {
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
