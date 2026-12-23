#include <FakeState.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "PageSidecar.h"
#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "sync/UploadState.h"

namespace {

using StatsCache::UpdateResult;
using StatsMath::NO_DAY;

constexpr int64_t DAY = 86400;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t TODAY = 9800;       // 2026-10-30

const std::string LOG = SessionLogReader::LOG_PATH;
const char* const DOC_A = "0123456789abcdef0123456789abcdef";
const char* const DOC_B = "fedcba9876543210fedcba9876543210";

int64_t at(const int32_t day, const int hour = 12) { return EPOCH + int64_t{day} * DAY + hour * 3600; }

std::string docId(const int n) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032x", n + 1);
  return doc;
}

struct Line {
  std::string doc = DOC_A;
  int64_t start = 0;
  uint32_t secs = 600;
  int tz = 0;
  int from = 0;
  int to = 100;
  std::string title = "Book A";
};

std::string json(const Line& l) {
  return "{\"doc\":\"" + l.doc + "\",\"title\":\"" + l.title + "\",\"start\":" + std::to_string(l.start) +
         ",\"secs\":" + std::to_string(l.secs) + ",\"tz\":" + std::to_string(l.tz) +
         ",\"from\":" + std::to_string(l.from) + ",\"to\":" + std::to_string(l.to) + "}\n";
}

void append(const std::string& text) { fake::add(LOG, fake::contents(LOG) + text); }
void append(const Line& l) { append(json(l)); }

std::unique_ptr<StatsCache::Summary> loaded() {
  auto summary = std::make_unique<StatsCache::Summary>();
  EXPECT_TRUE(StatsCache::load(*summary));
  return summary;
}

// The same figures from a full log pass, the way StatsMath is meant to be fed.
std::unique_ptr<StatsMath::Accumulator> reference(const bool clock, const int32_t today) {
  auto acc = std::make_unique<StatsMath::Accumulator>(clock, today);
  SessionLogReader reader;
  EXPECT_TRUE(reader.open(0));
  SessionLogReader::Session s;
  while (reader.next(s)) {
    uint16_t pages = 0;
    const bool known = PageSidecar::find(s.start, pages);
    acc->add(s, known, pages);
  }
  return acc;
}

void expectSameTotals(const StatsMath::Totals& a, const StatsMath::Totals& b) {
  EXPECT_EQ(a.sessions, b.sessions);
  EXPECT_EQ(a.seconds, b.seconds);
  EXPECT_EQ(a.avgSessionSeconds, b.avgSessionSeconds);
  EXPECT_EQ(a.longestSessionSeconds, b.longestSessionSeconds);
  EXPECT_EQ(a.booksFinished, b.booksFinished);
  EXPECT_EQ(a.pages, b.pages);
  EXPECT_EQ(a.pagesPerMinuteTenths, b.pagesPerMinuteTenths);
  EXPECT_EQ(a.undatedSessions, b.undatedSessions);
  EXPECT_EQ(a.readingDays, b.readingDays);
  EXPECT_EQ(a.firstDay, b.firstDay);
}

// Cache figures equal a full Accumulator pass over the log.
void expectMatchesLog(const bool clock, const int32_t today) {
  const auto summary = loaded();
  const auto acc = reference(clock, today);
  expectSameTotals(summary->totals(), acc->totals());

  StatsMath::ScreenDays fromCache{};
  StatsMath::ScreenDays fromLog{};
  const bool cacheHas = summary->screenDays(clock, today, fromCache);
  ASSERT_EQ(cacheHas, acc->screenDays(fromLog));
  if (cacheHas) {
    EXPECT_EQ(fromCache.todaySeconds, fromLog.todaySeconds);
    EXPECT_EQ(0, std::memcmp(fromCache.lastDaysSeconds, fromLog.lastDaysSeconds, sizeof(fromLog.lastDaysSeconds)));
    EXPECT_EQ(fromCache.sevenDayAvgSeconds, fromLog.sevenDayAvgSeconds);
    EXPECT_EQ(fromCache.thisWeekSeconds, fromLog.thisWeekSeconds);
    EXPECT_EQ(fromCache.currentStreak, fromLog.currentStreak);
    EXPECT_EQ(fromCache.longestStreak, fromLog.longestStreak);
    EXPECT_EQ(0, std::memcmp(fromCache.tod, fromLog.tod, sizeof(fromLog.tod)));
    EXPECT_EQ(0, std::memcmp(fromCache.dow, fromLog.dow, sizeof(fromLog.dow)));
    EXPECT_EQ(0, std::memcmp(fromCache.calendar, fromLog.calendar, sizeof(fromLog.calendar)));
  }

  StatsMath::Snapshot snapCache{};
  StatsMath::Snapshot snapLog{};
  summary->snapshot(today, snapCache);
  acc->snapshot(snapLog);
  EXPECT_EQ(snapCache.sessions, snapLog.sessions);
  EXPECT_EQ(snapCache.seconds, snapLog.seconds);
  EXPECT_EQ(snapCache.pages, snapLog.pages);
  EXPECT_EQ(snapCache.completed, snapLog.completed);
  EXPECT_EQ(0, std::memcmp(snapCache.tod, snapLog.tod, sizeof(snapLog.tod)));
  EXPECT_EQ(0, std::memcmp(snapCache.dow, snapLog.dow, sizeof(snapLog.dow)));
  EXPECT_EQ(snapCache.anchorDay, snapLog.anchorDay);
  EXPECT_EQ(snapCache.streak, snapLog.streak);
  EXPECT_STREQ(snapCache.historyB64, snapLog.historyB64);
}

// About two months of reading on two books: streaks, gaps, a finish and a reread.
void writeMixedLog() {
  for (int32_t d = TODAY - 60; d <= TODAY; d++) {
    if (d % 5 == 1) continue;  // gaps break streaks
    Line l;
    l.start = at(d, 7 + d % 15);
    l.secs = 300 + static_cast<uint32_t>(d % 7) * 120;
    l.from = (d - (TODAY - 60)) * 150;
    l.to = l.from + 150;
    if (d == TODAY - 30) l.to = 10000;  // finished
    if (d > TODAY - 30) {
      l.doc = DOC_B;
      l.title = "Book B";
      l.from = 100;
      l.to = 200;
    }
    append(l);
  }
  Line reread;
  reread.start = at(TODAY - 2, 21);
  reread.from = 0;
  reread.to = 10000;
  append(reread);  // DOC_A finishes again: does not count twice
}

std::string cacheBytes() { return fake::contents(StatsCache::PATH); }

class StatsCacheTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::resetAll();
    fake::failReplace = false;
    fake::sidecarOpens = 0;
    fake::sidecarBytesRead = 0;
    fake::failSidecarOpen = false;
  }
};

TEST_F(StatsCacheTest, MissingLogBuildsAnEmptyCache) {
  EXPECT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string bytes = cacheBytes();
  ASSERT_EQ(StatsCache::HEADER_SIZE, bytes.size());
  EXPECT_EQ(StatsCache::VERSION, static_cast<uint8_t>(bytes[0]));
  const auto summary = loaded();
  EXPECT_EQ(0u, summary->sessions);
  EXPECT_EQ(0u, summary->bookCount);
  EXPECT_EQ(NO_DAY, summary->firstDay);
  EXPECT_FALSE(fake::files.count(StatsCache::TEMP_PATH));
  EXPECT_EQ(UpdateResult::UNCHANGED, StatsCache::update());
}

TEST_F(StatsCacheTest, HeaderStoresVersionOffsetAndLogSize) {
  writeMixedLog();
  append("{\"doc\":\"" + std::string(DOC_A) + "\",\"start\":");  // unfinished last line
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string bytes = cacheBytes();
  const std::string log = fake::contents(LOG);
  const auto u32 = [&](const size_t i) {
    return uint32_t{static_cast<uint8_t>(bytes[i])} | uint32_t{static_cast<uint8_t>(bytes[i + 1])} << 8 |
           uint32_t{static_cast<uint8_t>(bytes[i + 2])} << 16 | uint32_t{static_cast<uint8_t>(bytes[i + 3])} << 24;
  };
  EXPECT_EQ(StatsCache::VERSION, static_cast<uint8_t>(bytes[0]));
  EXPECT_EQ(log.rfind('\n') + 1, u32(4));
  EXPECT_EQ(log.size(), u32(8));
  const auto summary = loaded();
  EXPECT_EQ(bytes.size(), StatsCache::HEADER_SIZE + summary->dayCount * StatsCache::DAY_RECORD_SIZE +
                              summary->bookCount * StatsCache::BOOK_RECORD_SIZE);
}

TEST_F(StatsCacheTest, FullBuildMatchesLogPassWithClock) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  expectMatchesLog(true, TODAY);
  expectMatchesLog(true, TODAY + 3);  // today unread: streak ends yesterday or earlier
  const auto summary = loaded();
  EXPECT_EQ(1u, summary->booksFinished);
  EXPECT_EQ(2u, summary->bookCount);
}

TEST_F(StatsCacheTest, IncrementalUpdateReadsOnlyNewLinesAndMatchesRebuild) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const uint32_t firstOffset = loaded()->logOffset;
  Line next;
  next.doc = DOC_B;
  next.title = "Book B, new title";
  next.start = at(TODAY, 22);
  next.from = 9000;
  next.to = 10000;
  append(next);
  Line other;
  other.doc = docId(7);
  other.title = "Third";
  other.start = at(TODAY, 23);
  append(other);
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  EXPECT_GT(loaded()->logOffset, firstOffset);
  expectMatchesLog(true, TODAY);

  // The incremental file is byte for byte the file a rebuild writes.
  const std::string incremental = cacheBytes();
  fake::files.erase(StatsCache::PATH);
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(incremental, cacheBytes());

  StatsCache::Book b{};
  ASSERT_TRUE(StatsCache::findBook(DOC_B, b));
  EXPECT_TRUE(b.finished);
  EXPECT_EQ(TODAY, b.finishDay);
  EXPECT_STREQ("Book B, new title", b.title);
  EXPECT_EQ(10000, b.lastToBp);
  EXPECT_EQ(2u, loaded()->booksFinished);
}

TEST_F(StatsCacheTest, FinishInALaterUpdateDoesNotCountAgain) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  ASSERT_EQ(1u, loaded()->booksFinished);
  StatsCache::Book before{};
  ASSERT_TRUE(StatsCache::findBook(DOC_A, before));
  ASSERT_TRUE(before.finished);
  Line again;
  again.start = at(TODAY, 23);
  again.from = 9500;
  again.to = 10000;
  append(again);
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  EXPECT_EQ(1u, loaded()->booksFinished);
  StatsCache::Book a{};
  ASSERT_TRUE(StatsCache::findBook(DOC_A, a));
  EXPECT_EQ(TODAY - 30, a.finishDay);
  expectMatchesLog(true, TODAY);
}

// Documented difference: the cache cannot drop a day after today, Accumulator can.
TEST_F(StatsCacheTest, DayAfterTodayStillCountsInTheCache) {
  for (int32_t d = TODAY - 5; d <= TODAY; d++) {
    Line l;
    l.start = at(d);
    append(l);
    if (d == TODAY - 3) {
      Line future = l;
      future.start = at(TODAY + 400);  // clock error
      append(future);
    }
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(7u, summary->readingDays);
  // Days after the future one are older than it: they still join the run of real days.
  EXPECT_EQ(6u, summary->longestRun);
  StatsMath::ScreenDays days{};
  ASSERT_TRUE(summary->screenDays(true, TODAY, days));
  EXPECT_EQ(6u, days.currentStreak);
  EXPECT_EQ(6u, days.longestStreak);  // the 730-day window still finds the run
  StatsMath::Snapshot snap{};
  summary->snapshot(TODAY, snap);
  EXPECT_EQ(6u, snap.streak);
}

TEST_F(StatsCacheTest, NoNewLinesLeavesTheFileAlone) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string before = cacheBytes();
  fake::failWrite = 0;  // any write would fail
  EXPECT_EQ(UpdateResult::UNCHANGED, StatsCache::update());
  EXPECT_EQ(before, cacheBytes());
}

TEST_F(StatsCacheTest, UnfinishedLastLineCountsOnceWhenCompleted) {
  Line l;
  l.start = at(TODAY);
  const std::string text = json(l);
  append(text.substr(0, 20));
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(0u, loaded()->sessions);
  append(text.substr(20));
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  EXPECT_EQ(1u, loaded()->sessions);
  EXPECT_EQ(UpdateResult::UNCHANGED, StatsCache::update());
  EXPECT_EQ(1u, loaded()->sessions);
}

TEST_F(StatsCacheTest, ShrunkLogRebuildsFromTheNewLog) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  fake::files.erase(LOG);
  Line l;
  l.doc = docId(3);
  l.start = at(TODAY - 1);
  l.secs = 1234;
  append(l);
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(1u, summary->sessions);
  EXPECT_EQ(1234u, summary->seconds);
  EXPECT_EQ(1u, summary->bookCount);
  EXPECT_EQ(1u, summary->dayCount);
  EXPECT_FALSE(StatsCache::findBook(DOC_A, *std::make_unique<StatsCache::Book>()));
  expectMatchesLog(true, TODAY);
}

TEST_F(StatsCacheTest, ReplacedLogStillLargerThanOffsetButSmallerThanSizeRebuilds) {
  writeMixedLog();
  append(std::string(40, 'x'));  // unfinished tail: stored size is past the offset
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const auto before = loaded();
  std::string log = fake::contents(LOG);
  log.resize(before->logOffset + 10);  // between offset and the old size
  fake::add(LOG, log);
  EXPECT_EQ(UpdateResult::REBUILT, StatsCache::update());
}

TEST_F(StatsCacheTest, MissingLogAfterBuildRebuildsEmpty) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  fake::files.erase(LOG);
  EXPECT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(0u, loaded()->sessions);
}

TEST_F(StatsCacheTest, OtherVersionByteRebuilds) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string good = cacheBytes();
  std::string bytes = good;
  bytes[0] = static_cast<char>(StatsCache::VERSION + 1);
  fake::add(StatsCache::PATH, bytes);
  auto summary = std::make_unique<StatsCache::Summary>();
  EXPECT_FALSE(StatsCache::load(*summary));
  StatsCache::Book b{};
  EXPECT_FALSE(StatsCache::readBook(0, b));
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(good, cacheBytes());
}

TEST_F(StatsCacheTest, DamagedFileRebuilds) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string good = cacheBytes();

  fake::add(StatsCache::PATH, good.substr(0, good.size() - 1));  // cut book record
  EXPECT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(good, cacheBytes());

  std::string unsorted = good;
  std::swap(unsorted[StatsCache::HEADER_SIZE], unsorted[StatsCache::HEADER_SIZE + StatsCache::DAY_RECORD_SIZE]);
  std::swap(unsorted[StatsCache::HEADER_SIZE + 1], unsorted[StatsCache::HEADER_SIZE + StatsCache::DAY_RECORD_SIZE + 1]);
  fake::add(StatsCache::PATH, unsorted);
  EXPECT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(good, cacheBytes());
}

TEST_F(StatsCacheTest, NoRtcLogKeepsDayBucketsForDatedSessions) {
  // X4: early sessions before any clock (start < 2000), later ones dated by SNTP.
  for (int i = 0; i < 5; i++) {
    Line l;
    l.start = 1000 + i * 4000;
    l.secs = 900;
    append(l);
  }
  for (int32_t d = TODAY - 10; d <= TODAY - 4; d++) {
    Line l;
    l.doc = DOC_B;
    l.start = at(d, 20);
    l.tz = -300;
    append(l);
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(5u, summary->undatedSessions);
  EXPECT_EQ(7u, summary->dayCount);
  StatsMath::ScreenDays days{};
  EXPECT_FALSE(summary->screenDays(false, NO_DAY, days));
  EXPECT_FALSE(summary->screenDays(false, TODAY, days));
  StatsMath::Snapshot snap{};
  summary->snapshot(NO_DAY, snap);
  EXPECT_EQ(TODAY - 4, snap.anchorDay);
  EXPECT_EQ(7u, snap.streak);
  EXPECT_EQ(7 * 600u, snap.tod[StatsMath::AFTERNOON]);  // 20:00 UTC at -05:00 is 15:00
  expectMatchesLog(false, NO_DAY);
  expectMatchesLog(false, TODAY);  // SNTP clock set, no chip
  StatsCache::Book a{};
  ASSERT_TRUE(StatsCache::findBook(DOC_A, a));
  EXPECT_EQ(NO_DAY, a.firstDay);
  EXPECT_EQ(5u, a.sessions);
  EXPECT_EQ(NO_DAY, a.newestWeek);
}

TEST_F(StatsCacheTest, ManyBooksNeedSeveralWritesAndStillMatch) {
  const int books = static_cast<int>(StatsCache::PENDING_BOOKS) * 3 + 5;
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < books; i++) {
      Line l;
      l.doc = docId(i);
      l.title = "Book " + std::to_string(i);
      l.start = at(TODAY - 40 + round * 20 + i % 10, 9 + i % 12);
      l.secs = 100 + i;
      l.from = round == 0 ? 0 : 5000;
      l.to = (round == 1 && i % 3 == 0) ? 10000 : 5000;
      append(l);
    }
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  expectMatchesLog(true, TODAY);
  const auto summary = loaded();
  EXPECT_EQ(static_cast<uint32_t>(books), summary->bookCount);
  EXPECT_EQ(static_cast<uint32_t>((books + 2) / 3), summary->booksFinished);

  for (int i = 0; i < books; i++) {
    StatsCache::Book b{};
    ASSERT_TRUE(StatsCache::readBook(static_cast<size_t>(i), b)) << i;
    EXPECT_EQ(docId(i), b.doc);  // file order is first appearance
    EXPECT_EQ(2u, b.sessions);
    EXPECT_EQ(2u * (100 + i), b.seconds);
    EXPECT_EQ(i % 3 == 0, b.finished);
  }
  StatsCache::Book none{};
  EXPECT_FALSE(StatsCache::readBook(static_cast<size_t>(books), none));

  size_t visited = 0;
  EXPECT_TRUE(StatsCache::forEachBook(
      [](const StatsCache::Book&, void* count) {
        ++*static_cast<size_t*>(count);
        return true;
      },
      &visited));
  EXPECT_EQ(static_cast<size_t>(books), visited);
}

TEST_F(StatsCacheTest, BookRecordFields) {
  Line first;
  first.start = at(TODAY - 20, 8);  // morning
  first.secs = 1200;
  first.title = "";
  append(first);
  Line second;
  second.start = at(TODAY - 2, 19);  // evening
  second.secs = 600;
  second.from = 9000;
  second.to = 10000;
  append(second);
  Line reopen;
  reopen.start = at(TODAY, 19);
  reopen.secs = 60;
  reopen.from = 10000;
  reopen.to = 10000;
  append(reopen);
  ASSERT_TRUE(PageSidecar::append(second.start, 30));
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());

  StatsCache::Book b{};
  ASSERT_TRUE(StatsCache::findBook("0123456789ABCDEF0123456789ABCDEF", b));
  EXPECT_STREQ(DOC_A, b.doc);
  EXPECT_STREQ("Book A", b.title);
  EXPECT_EQ(TODAY - 20, b.firstDay);
  EXPECT_EQ(TODAY, b.lastDay);
  EXPECT_TRUE(b.finished);
  EXPECT_EQ(TODAY - 2, b.finishDay);
  EXPECT_EQ(3u, b.sessions);
  EXPECT_EQ(1860u, b.seconds);
  EXPECT_EQ(30u, b.pages);
  EXPECT_EQ(600u, b.pagedSeconds);
  EXPECT_EQ(1200u, b.tod[StatsMath::MORNING]);
  EXPECT_EQ(660u, b.tod[StatsMath::EVENING]);
  EXPECT_EQ(TODAY - StatsMath::weekday(TODAY), b.newestWeek);
  uint32_t weekTotal = 0;
  for (const uint32_t w : b.weekSeconds) weekTotal += w;
  EXPECT_EQ(1860u, weekTotal);
  EXPECT_EQ(1200u, b.weekSeconds[StatsCache::BOOK_WEEKS - 4]);  // 20 days back is 3 weeks before this one
  EXPECT_FALSE(StatsCache::findBook("not a doc", b));
  EXPECT_FALSE(StatsCache::findBook(DOC_B, b));
  expectMatchesLog(true, TODAY);
}

TEST_F(StatsCacheTest, BookWeeksKeepTheNewestEight) {
  for (int w = 0; w < 12; w++) {
    Line l;
    l.start = at(TODAY - 7 * (11 - w));
    l.secs = 100 * static_cast<uint32_t>(w + 1);
    append(l);
    if (w == 5) ASSERT_NE(UpdateResult::FAILED, StatsCache::update());  // split across two updates
  }
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  StatsCache::Book b{};
  ASSERT_TRUE(StatsCache::findBook(DOC_A, b));
  for (size_t i = 0; i < StatsCache::BOOK_WEEKS; i++) EXPECT_EQ(100 * (i + 5), b.weekSeconds[i]) << i;
}

TEST_F(StatsCacheTest, DayTableKeepsTheNewestDaysAndCountsAll) {
  const int32_t days = static_cast<int32_t>(StatsCache::MAX_DAYS) + 40;
  for (int32_t d = 0; d < days; d++) {
    Line l;
    l.start = at(TODAY - days + 1 + d);
    append(l);
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(StatsCache::MAX_DAYS, summary->dayCount);
  EXPECT_EQ(static_cast<uint32_t>(days), summary->readingDays);
  EXPECT_EQ(TODAY - days + 1, summary->firstDay);
  EXPECT_EQ(TODAY - static_cast<int32_t>(StatsCache::MAX_DAYS) + 1, summary->days[0]);
  EXPECT_EQ(static_cast<uint32_t>(days), summary->longestRun);
  expectMatchesLog(true, TODAY);
  expectMatchesLog(false, NO_DAY);
}

TEST_F(StatsCacheTest, PagesComeFromTheSidecar) {
  writeMixedLog();
  // Sessions of the mixed log on these two days start at 7 + day % 15 o'clock.
  ASSERT_TRUE(PageSidecar::append(at(TODAY - 1, 7 + (TODAY - 1) % 15), 25));
  ASSERT_TRUE(PageSidecar::append(at(TODAY - 2, 7 + (TODAY - 2) % 15), 12));
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(37u, loaded()->pages);
  expectMatchesLog(true, TODAY);
}

TEST_F(StatsCacheTest, RebuildOpensTheSidecarOnce) {
  uint32_t expected = 0;
  for (int i = 0; i < 200; i++) {
    Line l;
    l.start = at(TODAY - 100, 6) + int64_t{i} * 3000;
    append(l);
    const auto pages = static_cast<uint16_t>(1 + i % 9);
    ASSERT_TRUE(PageSidecar::append(l.start, pages));
    expected += pages;
  }
  fake::sidecarOpens = 0;
  fake::sidecarBytesRead = 0;
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(1, fake::sidecarOpens);
  // In-order lookups read the file twice (index pass, forward pass); each pass
  // may overshoot by one 16-record chunk (96 bytes).
  const size_t fileSize = fake::contents(PageSidecar::PATH).size();
  EXPECT_LE(fake::sidecarBytesRead, 2 * fileSize + 2 * 96) << "file size " << fileSize;
  EXPECT_EQ(expected, loaded()->pages);
  expectMatchesLog(true, TODAY);
}

TEST_F(StatsCacheTest, FailedSidecarOpenInRebuildFallsBackToFind) {
  uint32_t expected = 0;
  for (int i = 0; i < 3; i++) {
    Line l;
    l.start = at(TODAY - 3 + i, 9);
    append(l);
    ASSERT_TRUE(PageSidecar::append(l.start, static_cast<uint16_t>(4 + i)));
    expected += 4 + i;
  }
  fake::sidecarOpens = 0;
  fake::failSidecarOpen = true;
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  // The cursor's open fails, so each of the 3 sessions calls find().
  EXPECT_EQ(4, fake::sidecarOpens);
  EXPECT_EQ(expected, loaded()->pages);
  expectMatchesLog(true, TODAY);
}

TEST_F(StatsCacheTest, IncrementalUpdateLooksUpEachNewSession) {
  Line first;
  first.start = at(TODAY - 5, 8);
  append(first);
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  for (int i = 0; i < 3; i++) {
    Line l;
    l.start = at(TODAY - 4, 8 + i);
    append(l);
    ASSERT_TRUE(PageSidecar::append(l.start, 4));
  }
  fake::sidecarOpens = 0;
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  EXPECT_EQ(3, fake::sidecarOpens);
  EXPECT_EQ(12u, loaded()->pages);
}

// Bytes are compared with a cache built one update() per line, which looks
// every session up with PageSidecar::find.
TEST_F(StatsCacheTest, RebuildMatchesFindForUnorderedSidecar) {
  const int64_t base = at(TODAY - 20, 6);
  // The clock goes back after the fourth session; the seventh start repeats the sixth.
  const int64_t starts[] = {base,        base + 1000, base + 2000, base + 3000,
                            base + 1500, base + 4000, base + 4000, base + 5000};
  std::vector<Line> lines;
  for (const int64_t start : starts) {
    Line l;
    l.start = start;
    lines.push_back(l);
  }
  // Sessions at index 1 and 7 have no record; the extra records match no line.
  PageSidecar::append(base, 3);
  PageSidecar::append(base + 2000, 5);
  PageSidecar::append(base + 2500, 99);  // extra
  PageSidecar::append(base + 3000, 7);
  PageSidecar::append(base + 1500, 2);
  PageSidecar::append(base + 4000, 6);
  PageSidecar::append(base + 4000, 8);   // duplicate start: the last record wins
  PageSidecar::append(base + 9000, 99);  // extra

  for (const Line& l : lines) append(l);
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string rebuilt = cacheBytes();
  expectMatchesLog(true, TODAY);

  fake::files.erase(StatsCache::PATH);
  fake::files.erase(LOG);
  for (const Line& l : lines) {
    append(l);
    EXPECT_NE(UpdateResult::FAILED, StatsCache::update());
  }
  EXPECT_EQ(rebuilt, cacheBytes());
  EXPECT_EQ(3u + 5u + 7u + 2u + 8u + 8u, loaded()->pages);
}

// Ten runs of three records: past MAX_RUNS the three oldest fold into one
// unsorted head, which covers base .. base + 6000. Run r starts at the last
// start of run r - 1, so the newer runs reach down to the head's top edge only.
TEST_F(StatsCacheTest, RebuildWithFoldedHeadMatchesFindAndOpensLittle) {
  const int64_t base = at(TODAY - 20, 6);
  ASSERT_GT(10u, PageSidecar::Cursor::MAX_RUNS);
  for (int run = 0; run < 10; run++) {
    for (int i = 0; i < 3; i++) {
      ASSERT_TRUE(PageSidecar::append(base + (2 * run + i) * 1000, static_cast<uint16_t>(run * 10 + i + 1)));
    }
  }
  std::vector<Line> lines;
  const auto add = [&](const int64_t start) {
    Line l;
    l.start = start;
    lines.push_back(l);
  };
  add(base + 500);                                     // in the head's range, no record anywhere
  add(base + 1000);                                    // in the head's range, record in the head only
  add(base + 3000);                                    // same
  for (int k = 6; k <= 20; k++) add(base + k * 1000);  // all in the newer runs
  for (const Line& l : lines) append(l);

  fake::sidecarOpens = 0;
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  // One open for the cursor, plus one PageSidecar::find per lookup that lands
  // in the head's range: base + 500, + 1000 and + 3000. The rest are held by
  // a newer run (base + 6000 is also the first start of run 3).
  EXPECT_EQ(4, fake::sidecarOpens);
  const std::string rebuilt = cacheBytes();
  expectMatchesLog(true, TODAY);

  fake::files.erase(StatsCache::PATH);
  fake::files.erase(LOG);
  for (const Line& l : lines) {
    append(l);
    EXPECT_NE(UpdateResult::FAILED, StatsCache::update());
  }
  EXPECT_EQ(rebuilt, cacheBytes());
}

TEST_F(StatsCacheTest, FailedWriteKeepsTheOldCache) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string before = cacheBytes();
  Line l;
  l.start = at(TODAY, 23);
  append(l);

  fake::failWrite = 2;
  EXPECT_EQ(UpdateResult::FAILED, StatsCache::update());
  EXPECT_EQ(before, cacheBytes());

  fake::failReplace = true;
  EXPECT_EQ(UpdateResult::FAILED, StatsCache::update());
  EXPECT_EQ(before, cacheBytes());

  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  expectMatchesLog(true, TODAY);
}

// A held session is logged when it is dated, after newer sessions: its day comes late in the log.
TEST_F(StatsCacheTest, LateOlderLineFillsAGapAndJoinsTheStreak) {
  for (const int32_t d : {TODAY - 4, TODAY - 3, TODAY - 1, TODAY}) {
    Line l;
    l.start = at(d);
    append(l);
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(2u, loaded()->longestRun);
  Line late;
  late.start = at(TODAY - 2);
  append(late);
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(TODAY, summary->lastDay);
  EXPECT_EQ(5u, summary->run);
  EXPECT_EQ(5u, summary->longestRun);
  EXPECT_EQ(5u, summary->readingDays);
  StatsMath::ScreenDays days;
  ASSERT_TRUE(summary->screenDays(true, TODAY, days));
  EXPECT_EQ(5u, days.currentStreak);
  EXPECT_EQ(5u, days.longestStreak);

  // The update gives what a rebuild of the same log gives.
  const std::string updated = cacheBytes();
  fake::add(StatsCache::PATH, "");
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(updated, cacheBytes());
}

TEST_F(StatsCacheTest, LateLineOlderThanAFullDayTableIsDroppedLikeInARebuild) {
  const int32_t days = static_cast<int32_t>(StatsCache::MAX_DAYS);
  for (int32_t d = 0; d < days; d++) {
    Line l;
    l.start = at(TODAY - days + 1 + d);
    append(l);
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  Line late;
  late.start = at(TODAY - days - 5);
  append(late);
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(StatsCache::MAX_DAYS, summary->dayCount);
  EXPECT_EQ(static_cast<uint32_t>(days), summary->longestRun);
  EXPECT_EQ(static_cast<uint32_t>(days), summary->run);
  EXPECT_EQ(TODAY - days - 5, summary->firstDay);
  const std::string updated = cacheBytes();
  fake::add(StatsCache::PATH, "");
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(updated, cacheBytes());
}

TEST_F(StatsCacheTest, LateLineOnAKnownDayLeavesTheStreaksAlone) {
  for (const int32_t d : {TODAY - 2, TODAY}) {
    Line l;
    l.start = at(d);
    append(l);
  }
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  Line late;
  late.start = at(TODAY - 2, 8);
  append(late);
  ASSERT_EQ(UpdateResult::UPDATED, StatsCache::update());
  const auto summary = loaded();
  EXPECT_EQ(1u, summary->run);
  EXPECT_EQ(1u, summary->longestRun);
  EXPECT_EQ(2u, summary->readingDays);
  EXPECT_EQ(3u, summary->sessions);
}

class TimezoneRule : public StatsCacheTest {
 protected:
  void SetUp() override {
    StatsCacheTest::SetUp();
    const char* tz = std::getenv("TZ");
    hadTz_ = tz != nullptr;
    if (hadTz_) savedTz_ = tz;
  }
  void TearDown() override {
    if (hadTz_) {
      setenv("TZ", savedTz_.c_str(), 1);
    } else {
      unsetenv("TZ");
    }
  }

 private:
  bool hadTz_ = false;
  std::string savedTz_;
};

TEST_F(TimezoneRule, HeaderStoresTheRuleTheCacheWasBuiltUnder) {
  setenv("TZ", "MST7", 1);
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(StatsCache::tzRule(), loaded()->tzRule);
  const std::string bytes = cacheBytes();
  uint32_t stored = 0;
  for (size_t i = 0; i < 4; i++) stored |= uint32_t{static_cast<uint8_t>(bytes[120 + i])} << (8 * i);
  EXPECT_EQ(StatsCache::tzRule(), stored);
  EXPECT_EQ(UpdateResult::UNCHANGED, StatsCache::update());
}

TEST_F(TimezoneRule, AnotherRuleRebuilds) {
  setenv("TZ", "MST7", 1);
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const uint32_t mst = StatsCache::tzRule();
  setenv("TZ", "CST6CDT,M3.2.0,M11.1.0", 1);
  EXPECT_NE(mst, StatsCache::tzRule());
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(StatsCache::tzRule(), loaded()->tzRule);
  EXPECT_EQ(UpdateResult::UNCHANGED, StatsCache::update());
  // The books are counted once: the same bytes as a build from nothing.
  const std::string rebuilt = cacheBytes();
  fake::add(StatsCache::PATH, "");
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(rebuilt, cacheBytes());
}

TEST_F(TimezoneRule, UnsetRuleIsTheEmptyRule) {
  unsetenv("TZ");
  const uint32_t unset = StatsCache::tzRule();
  setenv("TZ", "", 1);
  EXPECT_EQ(unset, StatsCache::tzRule());
}

// What firmware before the timezone rule wrote: version 1 and a 120-byte header.
TEST_F(StatsCacheTest, VersionOneCacheRebuilds) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string good = cacheBytes();
  std::string old = good.substr(0, 120) + good.substr(StatsCache::HEADER_SIZE);
  old[0] = 1;
  fake::add(StatsCache::PATH, old);
  auto summary = std::make_unique<StatsCache::Summary>();
  EXPECT_FALSE(StatsCache::load(*summary));
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(good, cacheBytes());
}

// What firmware with the 100% rule wrote: version 2, same layout, a book at 98% still open.
TEST_F(StatsCacheTest, VersionTwoCacheRebuildsWithThe98PercentRule) {
  append({DOC_A, at(TODAY - 9), 600, 0, 0, 9700});
  append({DOC_A, at(TODAY - 8), 600, 0, 9700, 9800});
  append({DOC_B, at(TODAY - 7), 600, 0, 0, 9700, "Book B"});
  UploadState upload;
  ASSERT_EQ(UploadState::Load::NONE, upload.load("reader@sync.test"));
  ASSERT_TRUE(upload.create("reader@sync.test"));
  const std::string log = fake::contents(LOG);
  const std::string uploadState = fake::contents(UploadState::PATH);
  ASSERT_GE(uploadState.size(), UploadState::HEADER_SIZE);

  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string good = cacheBytes();
  std::string old = good;
  old[0] = 2;
  old[44] = 0;  // books finished
  const size_t bookA = good.size() - 2 * StatsCache::BOOK_RECORD_SIZE;
  old[bookA + 178] = 0;                    // finished flag
  old.replace(bookA + 104, 4, 4, '\xff');  // finish day: NO_DAY
  fake::add(StatsCache::PATH, old);
  auto summary = std::make_unique<StatsCache::Summary>();
  EXPECT_FALSE(StatsCache::load(*summary));

  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(good, cacheBytes());
  EXPECT_EQ(1u, loaded()->booksFinished);
  StatsCache::Book b{};
  ASSERT_TRUE(StatsCache::findBook(DOC_A, b));
  EXPECT_TRUE(b.finished);
  EXPECT_EQ(TODAY - 8, b.finishDay);
  ASSERT_TRUE(StatsCache::findBook(DOC_B, b));
  EXPECT_FALSE(b.finished);
  expectMatchesLog(true, TODAY);

  EXPECT_EQ(log, fake::contents(LOG));
  EXPECT_EQ(uploadState, fake::contents(UploadState::PATH));  // holds the counter id
}

// Held sessions are shown by the read-time overlay only; the cache never reads their file.
TEST_F(StatsCacheTest, HeldSessionsFileDoesNotChangeTheCache) {
  writeMixedLog();
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  const std::string without = cacheBytes();
  fake::add("/.crosspoint/reading_held_v1.bin", std::string(512, '\x5a'));
  fake::add(StatsCache::PATH, "");
  ASSERT_EQ(UpdateResult::REBUILT, StatsCache::update());
  EXPECT_EQ(without, cacheBytes());
}

}  // namespace
