#include <HalStorage.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "PageSidecar.h"
#include "ReaderSession.h"

namespace {

// Arguments the readers pass to ReaderSession::noteTurn and noteTurns:
//   XTC   ReaderActivity::loop -> notePageTurn(!skip && !prevTriggered, changed)
//   EPUB  queued turns -> readerSession.noteTurns(forward, runTurns - queued);
//         single turns -> notePageTurn(!prevTriggered, succeeded);
//         chapter skip -> notePageTurn(false, succeeded)
void turn(ReaderSession& session, bool forward, bool succeeded, uint32_t ms, int64_t epoch) {
  session.noteTurn(forward, succeeded);
  session.onRenderComplete(ms, epoch, false, 0);
}

// A drained run of queued EPUB turns: `turns` succeeded before one render.
void run(ReaderSession& session, bool forward, int turns, uint32_t ms, int64_t epoch) {
  session.noteTurns(forward, turns);
  session.onRenderComplete(ms, epoch, false, 0);
}

std::string bytes(std::initializer_list<int> values) {
  std::string out;
  for (const int v : values) out.push_back(static_cast<char>(v));
  return out;
}

class Pages : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }
};

TEST_F(Pages, XtcForwardTurnsCountOnceEach) {
  ReaderSession session;
  session.onRenderComplete(0, 1000, false, 0);
  turn(session, true, true, 5000, 1005);    // next page
  turn(session, true, true, 10000, 1010);   // next page
  turn(session, false, true, 15000, 1015);  // previous page
  turn(session, false, true, 20000, 1020);  // skip: forward is false
  turn(session, true, false, 25000, 1025);  // next page at the last page: nothing changed
  EXPECT_EQ(session.forwardPages(), 2);
}

TEST_F(Pages, EpubForwardTurnsCountOnceEach) {
  ReaderSession session;
  session.onRenderComplete(0, 1000, false, 0);
  turn(session, true, true, 5000, 1005);    // single next turn
  run(session, true, 1, 10000, 1010);       // queued forward pass of one turn
  run(session, false, 1, 15000, 1015);      // queued back pass
  turn(session, false, true, 20000, 1020);  // chapter skip
  turn(session, true, false, 25000, 1025);  // turn that did not move
  EXPECT_EQ(session.forwardPages(), 2);
}

TEST_F(Pages, QueuedForwardRunCountsEveryTurn) {
  ReaderSession session;
  session.onRenderComplete(0, 1000, false, 0);
  run(session, true, 4, 5000, 1005);
  EXPECT_EQ(session.forwardPages(), 4);
  run(session, true, 0, 10000, 1010);  // run that did not move
  EXPECT_EQ(session.forwardPages(), 4);
  run(session, false, 3, 15000, 1015);  // back run
  EXPECT_EQ(session.forwardPages(), 4);
}

TEST_F(Pages, QueuedRunTracksActivityLikeOneTurn) {
  ReaderSession single;
  ReaderSession queued;
  for (ReaderSession* s : {&single, &queued}) s->onRenderComplete(0, 1000, false, 0);
  turn(single, true, true, 5000, 1005);
  run(queued, true, 3, 5000, 1005);
  turn(single, false, true, 9000, 1009);
  run(queued, false, 2, 9000, 1009);
  turn(single, true, false, 14000, 1014);
  run(queued, true, 0, 14000, 1014);
  EXPECT_EQ(queued.startTime(), single.startTime());
  EXPECT_EQ(queued.durationSeconds(), single.durationSeconds());
  EXPECT_EQ(queued.endProgressBp(), single.endProgressBp());
}

TEST_F(Pages, QueuedRunStopsAtMax) {
  ReaderSession session;
  for (int i = 0; i < UINT16_MAX - 2; ++i) session.noteTurn(true, true);
  session.noteTurns(true, 5);
  EXPECT_EQ(session.forwardPages(), UINT16_MAX);
  session.noteTurns(true, 5);
  EXPECT_EQ(session.forwardPages(), UINT16_MAX);
}

TEST_F(Pages, ReRendersDoNotCount) {
  ReaderSession session;
  session.onRenderComplete(0, 1000, false, 0);
  turn(session, true, true, 5000, 1005);
  session.onRenderComplete(9000, 1009, false, 0);  // refresh, menu close, orientation change
  session.onRenderComplete(12000, 1012, false, 0);
  EXPECT_EQ(session.forwardPages(), 1);
}

TEST_F(Pages, ResetClearsTheCounter) {
  ReaderSession session;
  session.noteTurn(true, true);
  session.reset();
  EXPECT_EQ(session.forwardPages(), 0);
}

TEST_F(Pages, CounterStopsAtMax) {
  ReaderSession session;
  for (int i = 0; i < 70000; ++i) session.noteTurn(true, true);
  EXPECT_EQ(session.forwardPages(), UINT16_MAX);
}

TEST_F(Pages, FlushedSessionGetsARecordKeyedByStart) {
  ReaderSession session;
  session.onRenderComplete(0, 1734000000, false, 0);
  turn(session, true, true, 30000, 1734000030);
  turn(session, true, true, 60000, 1734000060);
  ASSERT_TRUE(session.isEmitWorthy());
  ASSERT_TRUE(PageSidecar::append(session.startTime(), session.forwardPages()));

  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(1734000000, pages));
  EXPECT_EQ(pages, 2);
}

TEST_F(Pages, LayoutIsVersionThenSixByteRecords) {
  ASSERT_TRUE(PageSidecar::append(0x01020304, 0x0506));
  ASSERT_TRUE(PageSidecar::append(0x0A0B0C0D, 7));
  EXPECT_EQ(fake::contents(PageSidecar::PATH),
            bytes({1, 0x04, 0x03, 0x02, 0x01, 0x06, 0x05, 0x0D, 0x0C, 0x0B, 0x0A, 7, 0}));
  EXPECT_EQ(PageSidecar::RECORD_SIZE, 6u);
}

TEST_F(Pages, OlderSessionsHaveNoPageCount) {
  uint16_t pages = 99;
  EXPECT_FALSE(PageSidecar::find(1734000000, pages));  // no file yet
  ASSERT_TRUE(PageSidecar::append(1734000100, 3));
  EXPECT_FALSE(PageSidecar::find(1734000000, pages));  // file, but no record for this start
  EXPECT_EQ(pages, 99);
}

TEST_F(Pages, LastRecordForAStartWins) {
  ASSERT_TRUE(PageSidecar::append(1734000000, 3));
  ASSERT_TRUE(PageSidecar::append(1734000000, 5));
  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(1734000000, pages));
  EXPECT_EQ(pages, 5);
}

TEST_F(Pages, FindsRecordsPastTheFirstReadChunk) {
  for (uint32_t i = 1; i <= 40; ++i) ASSERT_TRUE(PageSidecar::append(1734000000 + i, static_cast<uint16_t>(i)));
  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(1734000040, pages));
  EXPECT_EQ(pages, 40);
}

TEST_F(Pages, UnknownVersionIsIgnoredAndStartedOver) {
  fake::add(PageSidecar::PATH, bytes({2, 1, 2, 3, 4, 5, 6}));
  uint16_t pages = 0;
  EXPECT_FALSE(PageSidecar::find(0x04030201, pages));
  ASSERT_TRUE(PageSidecar::append(1734000000, 4));
  EXPECT_EQ(fake::contents(PageSidecar::PATH).size(), 1 + PageSidecar::RECORD_SIZE);
  EXPECT_EQ(fake::contents(PageSidecar::PATH)[0], 1);
  ASSERT_TRUE(PageSidecar::find(1734000000, pages));
  EXPECT_EQ(pages, 4);
}

TEST_F(Pages, PartialRecordIsCutBeforeAppend) {
  ASSERT_TRUE(PageSidecar::append(1734000000, 3));
  fake::shortWrite = 2;  // power cut in the middle of a record
  PageSidecar::append(1734000050, 9);
  EXPECT_EQ(fake::contents(PageSidecar::PATH).size(), 1 + PageSidecar::RECORD_SIZE + 2);

  ASSERT_TRUE(PageSidecar::append(1734000100, 6));
  EXPECT_EQ(fake::contents(PageSidecar::PATH).size(), 1 + 2 * PageSidecar::RECORD_SIZE);
  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(1734000000, pages));
  EXPECT_EQ(pages, 3);
  ASSERT_TRUE(PageSidecar::find(1734000100, pages));
  EXPECT_EQ(pages, 6);
}

TEST_F(Pages, StartOutsideUint32WritesNothing) {
  EXPECT_FALSE(PageSidecar::append(0, 1));
  EXPECT_FALSE(PageSidecar::append(-5, 1));
  EXPECT_FALSE(PageSidecar::append(int64_t{UINT32_MAX} + 1, 1));
  EXPECT_FALSE(fake::files.count(PageSidecar::PATH));
}

TEST_F(Pages, FailedWriteReportsFalse) {
  fake::failWrite = 0;
  EXPECT_FALSE(PageSidecar::append(1734000000, 1));
}

// ---- PageSidecar::Cursor must answer exactly like PageSidecar::find ----

using Record = std::pair<uint32_t, uint16_t>;

// Version byte, then 6-byte little-endian records {uint32 start, uint16 pages}.
std::string sidecarBytes(const std::vector<Record>& records, const uint8_t version = PageSidecar::VERSION) {
  std::string out;
  out.push_back(static_cast<char>(version));
  for (const auto& [start, pages] : records) {
    for (int i = 0; i < 4; i++) out.push_back(static_cast<char>(start >> (8 * i)));
    out.push_back(static_cast<char>(pages));
    out.push_back(static_cast<char>(pages >> 8));
  }
  return out;
}

void writeSidecar(const std::vector<Record>& records) { fake::add(PageSidecar::PATH, sidecarBytes(records)); }

// One cursor, lookups in the given order, each compared with PageSidecar::find.
// Untouched outputs start at the same sentinel, so they are compared too.
void expectSameAsFind(const std::vector<int64_t>& lookups) {
  PageSidecar::Cursor cursor;
  cursor.open();
  for (const int64_t start : lookups) {
    uint16_t expectedPages = 0xBEEF;
    uint16_t pages = 0xBEEF;
    const bool expected = PageSidecar::find(start, expectedPages);
    const bool found = cursor.find(start, pages);
    EXPECT_EQ(expected, found) << "start " << start;
    EXPECT_EQ(expectedPages, pages) << "start " << start;
  }
}

// Ascending records start, start + step, ...; pages follow the index.
std::vector<Record> ascending(const uint32_t start, const uint32_t step, const int count) {
  std::vector<Record> records;
  for (int i = 0; i < count; i++) {
    records.push_back({start + static_cast<uint32_t>(i) * step, static_cast<uint16_t>(1 + i % 500)});
  }
  return records;
}

std::vector<int64_t> startsOf(const std::vector<Record>& records) {
  std::vector<int64_t> out;
  for (const auto& record : records) out.push_back(record.first);
  return out;
}

class PagesCursor : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }
};

TEST_F(PagesCursor, InOrderLookupsIncludeAbsentStarts) {
  writeSidecar(ascending(1000, 10, 20));
  std::vector<int64_t> lookups = {1, 999, 1000, 1005, 1010, 1011, 1100, 1190, 1195, 1200, 5000};
  expectSameAsFind(lookups);
}

TEST_F(PagesCursor, OutOfOrderLookupsReversedAndShuffled) {
  const auto records = ascending(1000, 10, 40);
  writeSidecar(records);
  std::vector<int64_t> lookups = startsOf(records);
  lookups.push_back(1005);
  lookups.push_back(7);
  std::sort(lookups.begin(), lookups.end());
  std::reverse(lookups.begin(), lookups.end());
  expectSameAsFind(lookups);

  std::mt19937 rng(12345);
  std::shuffle(lookups.begin(), lookups.end(), rng);
  expectSameAsFind(lookups);
}

TEST_F(PagesCursor, MissingAndExtraRecords) {
  writeSidecar({{100, 1}, {110, 2}, {130, 3}, {150, 4}, {170, 5}, {400, 6}});
  // 120, 140, 160 have no record; 110, 150, 170 and 400 have no lookup.
  expectSameAsFind({100, 120, 130, 140, 160, 180});
}

TEST_F(PagesCursor, ClockRegressionLastRunWins) {
  writeSidecar({{100, 1}, {200, 2}, {300, 3}, {150, 4}, {250, 5}, {350, 6}, {200, 7}, {220, 8}});
  expectSameAsFind({100, 150, 200, 220, 250, 300, 350});  // flush order
  expectSameAsFind({350, 300, 250, 220, 200, 150, 100});  // reverse
  uint16_t pages = 0;
  PageSidecar::Cursor cursor;
  cursor.open();
  ASSERT_TRUE(cursor.find(200, pages));
  EXPECT_EQ(7, pages);
}

TEST_F(PagesCursor, SameStartTwiceInARow) {
  writeSidecar({{100, 1}, {200, 2}, {200, 9}, {300, 3}});
  expectSameAsFind({100, 100, 200, 200, 300, 300, 150, 150});
}

// Past MAX_RUNS the oldest runs fold into one unsorted head; lookups that land
// there go through PageSidecar::find. The answers must still match it.
TEST_F(PagesCursor, MoreThanMaxRunsFoldsTheOldestRuns) {
  std::vector<Record> records;
  for (size_t run = 0; run < PageSidecar::Cursor::MAX_RUNS + 3; run++) {
    for (uint32_t i = 0; i < 4; i++) {
      records.push_back({100 + i * 10 + static_cast<uint32_t>(run), static_cast<uint16_t>(run * 10 + i + 1)});
    }
  }
  writeSidecar(records);
  expectSameAsFind({100, 110, 120, 130, 105, 133, 99, 140, 112});
  expectSameAsFind({133, 100, 112, 105});
}

TEST_F(PagesCursor, LargeFileSpansManyChunks) {
  const auto records = ascending(1000000, 7, 1500);
  writeSidecar(records);
  std::vector<int64_t> lookups = startsOf(records);
  lookups.push_back(1000003);  // absent
  std::sort(lookups.begin(), lookups.end());
  lookups.insert(lookups.end(), {1000000, 1010493, 1004000, 1000007, 1002000});  // back and forth
  expectSameAsFind(lookups);
}

TEST_F(PagesCursor, PartialTrailingRecordIsIgnored) {
  std::string file = sidecarBytes({{100, 1}, {200, 2}});
  file += file.substr(1, 5);  // five bytes of a third record
  file[file.size() - 5] = 44;
  fake::add(PageSidecar::PATH, file);
  expectSameAsFind({100, 200, 44, 300});
  // A whole record cut at 4 bytes is ignored too.
  fake::add(PageSidecar::PATH, sidecarBytes({{100, 1}}) + bytes(std::initializer_list<int>{200, 0, 0, 0}));
  expectSameAsFind({100, 200});
}

TEST_F(PagesCursor, OtherVersionByteFindsNothing) {
  fake::add(PageSidecar::PATH, sidecarBytes({{100, 1}, {200, 2}}, PageSidecar::VERSION + 1));
  expectSameAsFind({100, 200});
  fake::add(PageSidecar::PATH, sidecarBytes({{100, 1}}, 0));
  expectSameAsFind({100});
}

TEST_F(PagesCursor, NoFileFindsNothing) { expectSameAsFind({1, 100, 200}); }

TEST_F(PagesCursor, VersionByteOnlyFindsNothing) {
  writeSidecar({});
  expectSameAsFind({1, 100});
}

TEST_F(PagesCursor, InvalidStartsReturnFalse) {
  writeSidecar({{1, 5}, {UINT32_MAX, 6}});
  expectSameAsFind({0, -1, int64_t{UINT32_MAX} + 1, 1, UINT32_MAX});
  PageSidecar::Cursor cursor;
  cursor.open();
  uint16_t pages = 0xBEEF;
  EXPECT_FALSE(cursor.find(0, pages));
  EXPECT_FALSE(cursor.find(-1, pages));
  EXPECT_FALSE(cursor.find(int64_t{UINT32_MAX} + 1, pages));
  EXPECT_EQ(0xBEEF, pages);
  ASSERT_TRUE(cursor.find(UINT32_MAX, pages));
  EXPECT_EQ(6, pages);
}

TEST_F(PagesCursor, RandomFilesMatchFind) {
  std::mt19937 rng(20240607);
  const auto pick = [&](const uint32_t low, const uint32_t high) {
    return std::uniform_int_distribution<uint32_t>(low, high)(rng);
  };
  for (int round = 0; round < 300; round++) {
    std::vector<Record> records;
    std::vector<int64_t> flushOrder;
    const uint32_t runs = pick(1, 12);
    uint32_t start = pick(1000, 5000);
    for (uint32_t run = 0; run < runs; run++) {
      const uint32_t length = pick(1, 60);
      for (uint32_t i = 0; i < length; i++) {
        records.push_back({start, static_cast<uint16_t>(pick(0, 65535))});
        flushOrder.push_back(start);
        if (pick(0, 9) == 0 && i + 1 < length) {  // occasional duplicate start in another run later
          flushOrder.push_back(start);
        }
        start += pick(1, 40);
      }
      start = pick(1000, start);  // clock goes back, ranges may overlap
    }
    writeSidecar(records);

    std::vector<int64_t> lookups;
    for (const int64_t value : flushOrder) {
      if (pick(0, 5) == 0) continue;  // session without a record
      lookups.push_back(value);
      if (pick(0, 7) == 0) lookups.push_back(value + 1);  // absent start
    }
    for (int i = 0; i < 3 && lookups.size() > 1; i++) {
      std::swap(lookups[pick(0, static_cast<uint32_t>(lookups.size() - 1))],
                lookups[pick(0, static_cast<uint32_t>(lookups.size() - 1))]);
    }
    expectSameAsFind(lookups);
    if (::testing::Test::HasFailure()) FAIL() << "round " << round;
  }
}

TEST(PagesPerMinute, IsForwardPagesOverActiveMinutes) {
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(30, 600), 30u);  // 30 pages in 10 min = 3.0
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(1, 90), 6u);     // 0.66 rounds down to 0.6
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(5, 0), 0u);
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(UINT16_MAX, 1), 39321000u);
}

}  // namespace
