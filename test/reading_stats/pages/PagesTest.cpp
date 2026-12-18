#include <HalStorage.h>
#include <gtest/gtest.h>

#include <string>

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

TEST(PagesPerMinute, IsForwardPagesOverActiveMinutes) {
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(30, 600), 30u);  // 30 pages in 10 min = 3.0
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(1, 90), 6u);     // 0.66 rounds down to 0.6
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(5, 0), 0u);
  EXPECT_EQ(PageSidecar::pagesPerMinuteTenths(UINT16_MAX, 1), 39321000u);
}

}  // namespace
