#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "DateNote.h"
#include "FinishedBooksRows.h"

// Finished Books list order, titles, summary and Book Stats rows per time state.

namespace {

using namespace readingstats;
using namespace readingstats::finished;
using StatsMath::NO_DAY;

// Days since 2000-01-01 of a civil date (proleptic Gregorian, Howard Hinnant's algorithm).
int32_t dayOf(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int32_t sinceEpoch = era * 146097 + static_cast<int32_t>(doe) - 719468;
  return sinceEpoch - 10957;  // 2000-01-01 is 10957 days after 1970-01-01
}

StatsCache::Book makeBook(const char* title, const char* doc, int32_t firstDay, int32_t finishDay, uint32_t seconds,
                          uint32_t sessions) {
  StatsCache::Book b{};
  snprintf(b.doc, sizeof(b.doc), "%s", doc);
  snprintf(b.title, sizeof(b.title), "%s", title);
  b.firstDay = firstDay;
  b.lastDay = finishDay;
  b.finishDay = finishDay;
  b.seconds = seconds;
  b.sessions = sessions;
  b.newestWeek = NO_DAY;
  return b;
}

// The full book of the Book Stats story: 2026-11-10 to 2026-12-03, 9h 40m, 31 sessions.
StatsCache::Book fullBook() {
  StatsCache::Book b = makeBook("Dune", "abc", dayOf(2026, 11, 10), dayOf(2026, 12, 3), 34800, 31);
  b.pages = 512;
  b.pagedSeconds = 30000;
  b.tod[StatsMath::MORNING] = 100;
  b.tod[StatsMath::AFTERNOON] = 200;
  b.tod[StatsMath::EVENING] = 5000;
  b.tod[StatsMath::NIGHT] = 300;
  b.newestWeek = dayOf(2026, 11, 30);
  const uint32_t weeks[StatsCache::BOOK_WEEKS] = {0, 0, 0, 0, 600, 1200, 1800, 2400};
  memcpy(b.weekSeconds, weeks, sizeof(weeks));
  return b;
}

ListRow rowOf(int32_t day, uint32_t index) {
  ListRow r{};
  r.finishDay = day;
  r.bookIndex = index;
  return r;
}

std::string labels(const BookStatsRows& r) {
  std::string s;
  for (size_t i = 0; i < r.count; i++) s += std::string(i ? "," : "") + r.rows[i].label;
  return s;
}

class FinishedRowsTest : public ::testing::Test {
 protected:
  void SetUp() override { I18N.setLanguage(Language::EN); }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

TEST_F(FinishedRowsTest, DayHelperMatchesKnownConstant) {
  EXPECT_EQ(0, dayOf(2000, 1, 1));
  EXPECT_EQ(9833, dayOf(2026, 12, 3));
}

TEST_F(FinishedRowsTest, InsertNewestFirstOrdersByDayThenLaterIndexThenUndated) {
  const int32_t days[] = {100, 300, NO_DAY, 200, 300};
  ListRow rows[8];
  size_t count = 0;
  for (uint32_t i = 0; i < 5; i++) count = insertNewestFirst(rows, count, 8, rowOf(days[i], i));
  ASSERT_EQ(5u, count);
  const uint32_t expected[] = {4, 1, 3, 0, 2};
  for (size_t i = 0; i < 5; i++) EXPECT_EQ(expected[i], rows[i].bookIndex) << i;
  EXPECT_EQ(NO_DAY, rows[4].finishDay);
}

TEST_F(FinishedRowsTest, FullListKeepsNewestAndIgnoresOlderRow) {
  const int32_t days[] = {100, 300, NO_DAY, 200, 300};
  ListRow rows[2];
  size_t count = 0;
  for (uint32_t i = 0; i < 5; i++) count = insertNewestFirst(rows, count, 2, rowOf(days[i], i));
  ASSERT_EQ(2u, count);
  EXPECT_EQ(4u, rows[0].bookIndex);
  EXPECT_EQ(1u, rows[1].bookIndex);

  EXPECT_EQ(2u, insertNewestFirst(rows, count, 2, rowOf(50, 9)));
  EXPECT_EQ(4u, rows[0].bookIndex);
  EXPECT_EQ(1u, rows[1].bookIndex);
}

TEST_F(FinishedRowsTest, ListsBeforeIsConstexpr) {
  static_assert(listsBefore(300, 1, 200, 5), "newer day first");
  static_assert(!listsBefore(NO_DAY, 9, 5, 0), "undated last");
  SUCCEED();
}

TEST_F(FinishedRowsTest, CopyTitleShortAsIs) {
  char out[kTitleBytes];
  copyTitle(out, sizeof(out), "Dune");
  EXPECT_STREQ("Dune", out);
}

TEST_F(FinishedRowsTest, CopyTitleEmptyIsUntitled) {
  char out[kTitleBytes];
  copyTitle(out, sizeof(out), "");
  EXPECT_STREQ("Untitled book", out);
  copyTitle(out, sizeof(out), nullptr);
  EXPECT_STREQ("Untitled book", out);
}

TEST_F(FinishedRowsTest, ListRowNeverShowsTheDocumentHash) {
  ListRow row{};
  makeListRow(makeBook("", "0123456789abcdef0123456789abcdef", 1, 2, 60, 1), 0, true, row);
  EXPECT_STREQ("Untitled book", row.title);
  I18N.setLanguage(Language::ES);
  makeListRow(makeBook("", "0123456789abcdef0123456789abcdef", 1, 2, 60, 1), 0, true, row);
  EXPECT_STREQ("Libro sin t\xC3\xADtulo", row.title);
}

TEST_F(FinishedRowsTest, CopyTitleLongEndsWithEllipsisAtCharacterBoundary) {
  std::string title;
  for (int i = 0; i < 100; i++) title += "\xC3\xA9";  // é
  char out[kTitleBytes];
  memset(out, 'x', sizeof(out));
  copyTitle(out, sizeof(out), title.c_str());
  const size_t len = strlen(out);
  ASSERT_LT(len, sizeof(out));
  ASSERT_GE(len, 3u);
  EXPECT_EQ("\xE2\x80\xA6", std::string(out + len - 3));
  // Everything before the ellipsis is whole "é" characters.
  const std::string head(out, len - 3);
  ASSERT_EQ(0u, head.size() % 2);
  for (size_t i = 0; i < head.size(); i += 2) EXPECT_EQ("\xC3\xA9", head.substr(i, 2)) << i;
}

TEST_F(FinishedRowsTest, ListRowWithClockShowsDateTimeAndDays) {
  const StatsCache::Book b = fullBook();
  ListRow row{};
  makeListRow(b, 3, true, row);
  EXPECT_STREQ("Dec 3, 23 days, 9h 40m", row.detail);
  EXPECT_EQ(dayOf(2026, 12, 3), row.finishDay);
  EXPECT_EQ(3u, row.bookIndex);
  EXPECT_STREQ("Dune", row.title);
}

// The example of the design: a book of 3 days, 2 h 35 min, finished on December 21.
TEST_F(FinishedRowsTest, ListRowShowsDateDaysAndTime) {
  const StatsCache::Book b = makeBook("Dune", "abc", dayOf(2026, 12, 18), dayOf(2026, 12, 21), 9300, 4);
  ListRow row{};
  makeListRow(b, 0, true, row);
  EXPECT_STREQ("Dune", row.title);
  EXPECT_STREQ("Dec 21, 3 days, 2h 35m", row.detail);
  I18N.setLanguage(Language::ES);
  makeListRow(b, 0, true, row);
  EXPECT_STREQ("21 dic, 3 d\xC3\xAD\x61s, 2 h 35 min", row.detail);
}

TEST_F(FinishedRowsTest, ListRowLeavesUnknownPartsOut) {
  StatsCache::Book b = makeBook("Dune", "abc", NO_DAY, dayOf(2026, 12, 21), 9300, 4);
  ListRow row{};
  makeListRow(b, 0, true, row);
  EXPECT_STREQ("Dec 21, 2h 35m", row.detail);
  b.firstDay = dayOf(2026, 12, 18);
  makeListRow(b, 0, true, row, false);
  EXPECT_STREQ("Dec 21, 3 days", row.detail);
  makeListRow(b, 0, false, row, false);
  EXPECT_STREQ("", row.detail);
}

TEST_F(FinishedRowsTest, MonthGroupsCountTheirBooks) {
  const int32_t days[] = {dayOf(2026, 12, 31),
                          dayOf(2026, 12, 1),
                          dayOf(2026, 11, 30),
                          dayOf(2025, 12, 31),
                          dayOf(2025, 12, 5),
                          dayOf(2025, 12, 5),
                          NO_DAY,
                          NO_DAY};
  constexpr size_t kCount = 8;
  ListRow rows[kCount];
  size_t count = 0;
  // Inserted oldest first, so the list order comes from insertNewestFirst.
  for (size_t i = kCount; i-- > 0;) count = insertNewestFirst(rows, count, kCount, rowOf(days[i], i));
  ASSERT_EQ(kCount, count);
  // December of two years is two groups; the undated books are the last one.
  const size_t sizes[kCount] = {2, 0, 1, 3, 0, 0, 2, 0};
  for (size_t i = 0; i < kCount; i++) EXPECT_EQ(sizes[i], monthGroupSize(rows, count, i)) << i;
  EXPECT_EQ(0u, monthGroupSize(rows, count, kCount));
  EXPECT_EQ(0u, monthGroupSize(nullptr, 0, 0));
}

TEST_F(FinishedRowsTest, MonthHeadingEnglishAndSpanish) {
  char out[kHeadingBytes];
  EXPECT_TRUE(formatMonthHeading(out, sizeof(out), dayOf(2026, 12, 21), 3));
  EXPECT_STREQ("December 2026 \xC2\xB7 3", out);
  EXPECT_TRUE(formatMonthHeading(out, sizeof(out), NO_DAY, 2));
  EXPECT_STREQ("No date \xC2\xB7 2", out);
  I18N.setLanguage(Language::ES);
  EXPECT_TRUE(formatMonthHeading(out, sizeof(out), dayOf(2026, 12, 21), 3));
  EXPECT_STREQ("Diciembre de 2026 \xC2\xB7 3", out);
  EXPECT_TRUE(formatMonthHeading(out, sizeof(out), NO_DAY, 2));
  EXPECT_STREQ("Sin fecha \xC2\xB7 2", out);
}

TEST_F(FinishedRowsTest, ListRowWithoutClockShowsTimeOnly) {
  ListRow row{};
  makeListRow(fullBook(), 0, false, row);
  EXPECT_STREQ("9h 40m", row.detail);
}

TEST_F(FinishedRowsTest, ListRowWithClockButUndatedFinishShowsTimeOnly) {
  StatsCache::Book b = fullBook();
  b.finishDay = NO_DAY;
  ListRow row{};
  makeListRow(b, 0, true, row);
  EXPECT_STREQ("9h 40m", row.detail);
}

TEST_F(FinishedRowsTest, EmptyListText) {
  EXPECT_STREQ("No finished books yet. A book counts when you reach 98%.", tr(STR_RS_NO_FINISHED));
}

TEST_F(FinishedRowsTest, SummaryEnglishAndSpanish) {
  char out[kSummaryBytes];
  EXPECT_TRUE(formatSummary(out, sizeof(out), 7, 5, 2026));
  EXPECT_STREQ("7 books \xC2\xB7 5 this year", out);
  EXPECT_TRUE(formatSummary(out, sizeof(out), 7, 5, 0));
  EXPECT_STREQ("7 finished", out);

  I18N.setLanguage(Language::ES);
  EXPECT_TRUE(formatSummary(out, sizeof(out), 7, 5, 2026));
  EXPECT_STREQ("7 libros \xC2\xB7 5 este a\xC3\xB1o", out);
}

TEST_F(FinishedRowsTest, SplitSummaryEnglishAndSpanish) {
  char out[kSummaryBytes];
  formatSummary(out, sizeof(out), 7, 5, 2026);
  EXPECT_STREQ("5 this year", splitSummary(out));
  EXPECT_STREQ("7 books", out);
  formatSummary(out, sizeof(out), 7, 5, 0);
  EXPECT_EQ(nullptr, splitSummary(out));
  EXPECT_STREQ("7 finished", out);

  I18N.setLanguage(Language::ES);
  formatSummary(out, sizeof(out), 7, 5, 2026);
  EXPECT_STREQ("5 este a\xC3\xB1o", splitSummary(out));
  EXPECT_STREQ("7 libros", out);
}

TEST_F(FinishedRowsTest, BookStatsWithClockFullBook) {
  BookStatsRows r;
  buildBookStats(fullBook(), true, r);
  EXPECT_EQ("Started,Finished,Days to Finish,Reading Time,Sessions,Avg Session", labels(r));
  ASSERT_EQ(6u, r.count);
  const char* values[] = {"November 10, 2026", "December 3, 2026", "23", "9h 40m", "31", "18m"};
  for (size_t i = 0; i < 6; i++) EXPECT_STREQ(values[i], r.rows[i].value) << r.rows[i].label;
  // Only the date rows put the value below the label.
  for (size_t i = 0; i < 6; i++) EXPECT_EQ(i < 2, r.rows[i].valueBelow) << r.rows[i].label;

  ASSERT_EQ(4u, r.weeks);
  const uint32_t minutes[] = {10, 20, 30, 40};
  // Monday 2026-11-30 is ISO week 49, so the weeks are 46..49.
  const char* weekLabels[] = {"W46", "W47", "W48", "W49"};
  for (size_t i = 0; i < 4; i++) {
    EXPECT_EQ(minutes[i], r.weekMinutes[i]) << i;
    EXPECT_STREQ(weekLabels[i], r.weekLabels[i]) << i;
  }
}

TEST_F(FinishedRowsTest, BookStatsWithoutClockShowsTotalsOnly) {
  BookStatsRows r;
  buildBookStats(fullBook(), false, r);
  ASSERT_EQ(6u, r.count);
  const char* values[] = {"--", "--", "--", "9h 40m", "31", "18m"};
  for (size_t i = 0; i < 6; i++) {
    EXPECT_STREQ(values[i], r.rows[i].value) << r.rows[i].label;
    EXPECT_FALSE(r.rows[i].valueBelow) << r.rows[i].label;
  }
  EXPECT_EQ(0u, r.weeks);
}

// Trusted and estimated dates both show book dates; only never synced hides them.
TEST_F(FinishedRowsTest, BookDatesFollowTheTimeState) {
  using timeState::State;
  for (const State state : {State::Trusted, State::Estimated, State::NeverSynced}) {
    const bool known = state != State::NeverSynced;
    ListRow row{};
    makeListRow(fullBook(), 0, datesKnown(state), row);
    EXPECT_STREQ(known ? "Dec 3, 23 days, 9h 40m" : "9h 40m", row.detail) << static_cast<int>(state);
    BookStatsRows r;
    buildBookStats(fullBook(), datesKnown(state), r);
    EXPECT_EQ(6u, r.count) << static_cast<int>(state);
    EXPECT_STREQ(known ? "December 3, 2026" : "--", r.rows[1].value) << static_cast<int>(state);
    EXPECT_EQ(known ? 4u : 0u, r.weeks) << static_cast<int>(state);
  }
}

TEST_F(FinishedRowsTest, DateNoteIsEstimatedOrNeverSyncedOnly) {
  using timeState::State;
  EXPECT_EQ(nullptr, dateNote(State::Trusted));
  EXPECT_STREQ("Estimated until Wi-Fi sync", dateNote(State::Estimated));
  EXPECT_STREQ(tr(STR_RS_NEVER_SYNCED_NOTE), dateNote(State::NeverSynced));
  I18N.setLanguage(Language::ES);
  EXPECT_STREQ(tr(STR_RS_ESTIMATED_NOTE), dateNote(State::Estimated));
  EXPECT_STRNE("Estimated until Wi-Fi sync", dateNote(State::Estimated));
}

TEST_F(FinishedRowsTest, BookStatsUnknownValuesAndEmptyChart) {
  StatsCache::Book b = fullBook();
  b.sessions = 0;
  BookStatsRows r;
  buildBookStats(b, true, r);
  EXPECT_STREQ("--", r.rows[5].value);

  b = fullBook();
  b.finishDay = NO_DAY;
  buildBookStats(b, true, r);
  EXPECT_STREQ("November 10, 2026", r.rows[0].value);
  EXPECT_STREQ("--", r.rows[1].value);
  EXPECT_STREQ("--", r.rows[2].value);
  EXPECT_FALSE(r.rows[1].valueBelow);

  b = fullBook();
  b.newestWeek = NO_DAY;
  buildBookStats(b, true, r);
  EXPECT_EQ(0u, r.weeks);

  b = fullBook();
  memset(b.weekSeconds, 0, sizeof(b.weekSeconds));
  buildBookStats(b, true, r);
  EXPECT_EQ(0u, r.weeks);
}

TEST_F(FinishedRowsTest, DaysToFinishAndIsoWeek) {
  EXPECT_EQ(1u, daysToFinish(100, 100));
  EXPECT_EQ(5u, daysToFinish(100, 105));
  EXPECT_EQ(0u, daysToFinish(NO_DAY, 100));
  EXPECT_EQ(0u, daysToFinish(100, NO_DAY));
  EXPECT_EQ(0u, daysToFinish(100, 99));
  EXPECT_EQ(1u, isoWeek(dayOf(2024, 12, 30)));
  EXPECT_EQ(53u, isoWeek(dayOf(2020, 12, 28)));
  EXPECT_EQ(49u, isoWeek(dayOf(2026, 11, 30)));
}

}  // namespace
