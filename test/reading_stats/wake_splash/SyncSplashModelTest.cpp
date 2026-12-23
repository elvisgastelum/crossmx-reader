// What the "Syncing device" page says and marks (SV2-23), for each result and board. How it is drawn:
// SyncSplashDrawTest. With a real run behind it: SplashSyncTest.
#include <I18n.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "readingstats/ui/SyncSplashModel.h"

namespace {

using readingstats::SyncSplashModel;
using splashSync::Result;
using syncProcess::Outcome;
using syncProcess::Skip;
using syncProcess::Status;
using syncProcess::StepId;
using Marks = std::vector<std::string>;

constexpr StepId ORDER[] = {StepId::CLOCK, StepId::STATS_UP, StepId::BOOK, StepId::STATS_DOWN};

// The visible lines, as "<mark> <text>".
Marks lines(const SyncSplashModel& page) {
  Marks out;
  for (const auto line : {SyncSplashModel::CLOCK, SyncSplashModel::BOOK, SyncSplashModel::STATISTICS}) {
    const auto& row = page.row(line);
    if (row.hidden) continue;
    const char* mark = row.mark == SyncSplashModel::Mark::DONE      ? "tick "
                       : row.mark == SyncSplashModel::Mark::CURRENT ? "filled "
                                                                    : "empty ";
    out.push_back(mark + std::string(row.text));
  }
  return out;
}

class SyncSplashModelTest : public ::testing::Test {
 protected:
  SyncSplashModel page;
  Result result;
  int redraws = 0;

  void SetUp() override {
    I18N.setLanguage(Language::EN);
    start();
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  void start(const bool toBook = true, const bool withBook = true) {
    result = Result{};
    result.bookLineHidden = !withBook;
    redraws = 0;
    page.start(toBook, withBook, "Jane Eyre");
  }
  bool set(const StepId step, const Status status, const Skip skip = Skip::NONE, const bool online = true) {
    result.report.steps[static_cast<size_t>(step)] = {status, skip};
    const bool redraw = page.stepChanged(step, result, online);
    redraws += redraw;
    return redraw;
  }
  // The next step shows how the one before it ended.
  void begin(const StepId step, const bool online = true) { set(step, Status::RUNNING, Skip::NONE, online); }
  void end(const StepId step, const Status status, const bool online = true) {
    begin(step, online);
    EXPECT_FALSE(set(step, status, Skip::NONE, online)) << "drawn when the next step starts, or as the result";
  }
  void allDone() {
    for (const StepId step : ORDER) end(step, Status::DONE);
  }
  void continueFrom(const float here, const float there) {
    result.continuation.localPercentage = here;
    result.continuation.remote.percentage = there;
  }
  void finish(const Outcome outcome) {
    result.report.outcome = outcome;
    page.finish(result.report);
  }
};

TEST_F(SyncSplashModelTest, StartsWithTheClockAndTheThreeLines) {
  EXPECT_STREQ(page.title(), "Catching up");
  EXPECT_STREQ(page.footer(), "Press power to skip");
  EXPECT_EQ(lines(page), (Marks{"filled Clock", "empty Your place in Jane Eyre", "empty Reading statistics"}));
}

TEST_F(SyncSplashModelTest, EachEndOfAStepMovesTheFilledSquare) {
  end(StepId::CLOCK, Status::DONE);
  EXPECT_EQ(redraws, 0);
  end(StepId::STATS_UP, Status::DONE);
  EXPECT_EQ(redraws, 1);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "empty Your place in Jane Eyre", "filled Reading statistics"}));
  end(StepId::BOOK, Status::DONE);
  EXPECT_EQ(redraws, 2);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "filled Your place in Jane Eyre", "empty Reading statistics"}))
      << "the statistics line has a second step";
  begin(StepId::STATS_DOWN);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "tick Your place in Jane Eyre", "filled Reading statistics"}));
  EXPECT_STREQ(page.title(), "Catching up");
  set(StepId::STATS_DOWN, Status::DONE);
  EXPECT_EQ(redraws, 3) << "the last of the four pictures is the result";
}

TEST_F(SyncSplashModelTest, AClockThatHoldsTheTimeGetsATick) {
  set(StepId::CLOCK, Status::SKIPPED, Skip::TIME_SET);
  begin(StepId::STATS_UP, /*online=*/false);  // the join comes after this
  EXPECT_EQ(redraws, 1);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "empty Your place in Jane Eyre", "filled Reading statistics"}));
}

TEST_F(SyncSplashModelTest, AFailedStepLosesItsSquareWhileTheOthersGoOn) {
  for (const Status status : {Status::FAILED, Status::UNFINISHED}) {
    start();
    end(StepId::CLOCK, status);
    begin(StepId::STATS_UP);
    EXPECT_EQ(redraws, 1);
    EXPECT_EQ(lines(page), (Marks{"empty Clock", "empty Your place in Jane Eyre", "filled Reading statistics"}));
  }
}

TEST_F(SyncSplashModelTest, StepsThatEndTogetherWithTheRunAreNotDrawnOneByOne) {
  for (const bool withBook : {true, false}) {
    // No network.
    start(true, withBook);
    end(StepId::CLOCK, Status::FAILED, false);
    end(StepId::STATS_UP, Status::FAILED, false);
    if (withBook) {
      end(StepId::BOOK, Status::FAILED, false);
    } else {
      set(StepId::BOOK, Status::SKIPPED, Skip::NO_BOOK, false);
    }
    end(StepId::STATS_DOWN, Status::FAILED, false);
    EXPECT_EQ(redraws, 0);
    // A power press or the limit in the first step: no other step starts.
    start(true, withBook);
    end(StepId::CLOCK, Status::UNFINISHED);
    set(StepId::STATS_UP, Status::UNFINISHED);
    set(StepId::BOOK, withBook ? Status::UNFINISHED : Status::SKIPPED, withBook ? Skip::NONE : Skip::NO_BOOK);
    set(StepId::STATS_DOWN, Status::UNFINISHED);
    EXPECT_EQ(redraws, 0);
  }
}

TEST_F(SyncSplashModelTest, TheSamePictureIsNotDrawnAgain) {
  // No book: the statistics line stays the current one.
  start(true, false);
  end(StepId::CLOCK, Status::DONE);
  end(StepId::STATS_UP, Status::DONE);
  set(StepId::BOOK, Status::SKIPPED, Skip::NO_BOOK);
  begin(StepId::STATS_DOWN);
  EXPECT_EQ(redraws, 1);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "filled Reading statistics"}));

  // No account: only the clock runs, and the result follows it.
  start(true, false);
  end(StepId::CLOCK, Status::DONE);
  set(StepId::STATS_UP, Status::SKIPPED, Skip::NO_STEP);
  set(StepId::BOOK, Status::SKIPPED, Skip::NO_BOOK);
  set(StepId::STATS_DOWN, Status::SKIPPED, Skip::NO_STEP);
  EXPECT_EQ(redraws, 0);
}

TEST_F(SyncSplashModelTest, AfterADropInTheMiddleThePageFollowsOnceTheNetworkIsBack) {
  end(StepId::CLOCK, Status::DONE);
  begin(StepId::STATS_UP);
  set(StepId::STATS_UP, Status::FAILED, Skip::NONE, false);
  begin(StepId::BOOK, false);
  EXPECT_EQ(redraws, 1);
  set(StepId::BOOK, Status::DONE);
  begin(StepId::STATS_DOWN);
  EXPECT_EQ(redraws, 2);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "tick Your place in Jane Eyre", "filled Reading statistics"}));
}

TEST_F(SyncSplashModelTest, AllDoneSaysAllCaughtUp) {
  allDone();
  finish(Outcome::DONE);
  EXPECT_STREQ(page.title(), "All caught up");
  EXPECT_STREQ(page.footer(), "Opening your book");
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "tick Your place in Jane Eyre", "tick Reading statistics"}));
  EXPECT_STREQ(page.row(SyncSplashModel::BOOK).note, "");
}

TEST_F(SyncSplashModelTest, AMoveIsToldUnderTheBook) {
  allDone();
  continueFrom(0.38f, 0.437f);
  page.moved(result.continuation);
  finish(Outcome::DONE);
  EXPECT_STREQ(page.title(), "All caught up");
  EXPECT_STREQ(page.row(SyncSplashModel::BOOK).note, "Moved from 38% to 44%");
  EXPECT_STREQ(page.footer(), "Opening your book");

  continueFrom(0.4361f, 0.4389f);
  page.moved(result.continuation);
  EXPECT_STREQ(page.row(SyncSplashModel::BOOK).note, "Moved from 43.61% to 43.89%") << "a short move";
}

TEST_F(SyncSplashModelTest, WithoutANetworkItIsNotSynced) {
  for (const StepId step : ORDER) end(step, Status::FAILED, false);
  finish(Outcome::NO_WIFI);
  EXPECT_STREQ(page.title(), "Not synced");
  EXPECT_STREQ(page.footer(), "No Wi-Fi. Opening your book.");
  EXPECT_EQ(lines(page), (Marks{"empty Clock", "empty Your place in Jane Eyre", "empty Reading statistics"}));

  // A position that an earlier wake kept can still move the book.
  continueFrom(0.38f, 0.44f);
  page.moved(result.continuation);
  finish(Outcome::NO_WIFI);
  EXPECT_EQ(lines(page)[1], "tick Your place in Jane Eyre");
  EXPECT_STREQ(page.title(), "Not synced");
}

TEST_F(SyncSplashModelTest, AnotherFailureDoesNotBlameTheWifi) {
  end(StepId::CLOCK, Status::DONE);
  end(StepId::STATS_UP, Status::DONE);
  end(StepId::BOOK, Status::FAILED);
  end(StepId::STATS_DOWN, Status::DONE);
  for (const Outcome outcome : {Outcome::FAILED, Outcome::UNFINISHED}) {
    finish(outcome);
    EXPECT_STREQ(page.title(), "Not synced");
    EXPECT_STREQ(page.footer(), "Opening your book");
  }
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "empty Your place in Jane Eyre", "tick Reading statistics"}));
}

TEST_F(SyncSplashModelTest, WithoutABookOrStatisticsTheirLinesAreHidden) {
  start(true, false);
  EXPECT_EQ(lines(page), (Marks{"filled Clock", "empty Reading statistics"}));
  end(StepId::CLOCK, Status::DONE);
  set(StepId::STATS_UP, Status::SKIPPED, Skip::UNSUPPORTED);
  begin(StepId::STATS_DOWN);
  EXPECT_EQ(lines(page), (Marks{"tick Clock"}));

  start();
  end(StepId::CLOCK, Status::DONE);
  set(StepId::STATS_UP, Status::SKIPPED, Skip::UNSUPPORTED);
  end(StepId::BOOK, Status::DONE);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "filled Your place in Jane Eyre"}));
  set(StepId::STATS_DOWN, Status::SKIPPED, Skip::UNSUPPORTED);
  finish(Outcome::DONE);
  EXPECT_EQ(lines(page), (Marks{"tick Clock", "tick Your place in Jane Eyre"}));
  EXPECT_STREQ(page.title(), "All caught up");
}

TEST_F(SyncSplashModelTest, AQuestionHasNoFooterAndTheAnswerGivesTheResult) {
  allDone();
  continueFrom(0.38f, 0.44f);
  page.hold(result.report);
  EXPECT_STREQ(page.title(), "Catching up");
  EXPECT_STREQ(page.footer(), "");
  EXPECT_EQ(lines(page)[1], "tick Your place in Jane Eyre");

  finish(Outcome::DONE);  // Stay
  EXPECT_STREQ(page.title(), "All caught up");
  EXPECT_STREQ(page.row(SyncSplashModel::BOOK).note, "");

  page.moveFailed();  // Continue, but the page could not be saved
  finish(Outcome::DONE);
  EXPECT_STREQ(page.title(), "Not synced");
  EXPECT_STREQ(page.row(SyncSplashModel::BOOK).note, tr(STR_SAVE_PROGRESS_FAILED));
  EXPECT_EQ(lines(page)[1], "empty Your place in Jane Eyre");
}

TEST_F(SyncSplashModelTest, AWakeToHomeOpensNoBook) {
  start(false);
  allDone();
  finish(Outcome::DONE);
  EXPECT_STREQ(page.title(), "All caught up");
  EXPECT_STREQ(page.footer(), "");
  finish(Outcome::NO_WIFI);
  EXPECT_STREQ(page.footer(), "Wi-Fi not connected");
}

TEST_F(SyncSplashModelTest, OnlyAConfirmedX4LeavesWithARestart) {
  using sleepPolicy::Board;
  EXPECT_EQ(splashSync::endOn(Board::X4), splashSync::End::RESTART_KEEPING_SCREEN);
  for (const Board board : {Board::Unsure, Board::Other}) {
    EXPECT_EQ(splashSync::endOn(board), splashSync::End::OPEN_DIRECTLY);
  }
}

TEST_F(SyncSplashModelTest, ALongTitleIsCutAtACharacter) {
  std::string title;
  while (title.size() < 400) title += "\xc3\xa9";
  page.start(true, true, title.c_str());
  const std::string text = page.row(SyncSplashModel::BOOK).text;
  const std::string prefix = "Your place in ";
  ASSERT_EQ(text.rfind(prefix, 0), 0u);
  EXPECT_EQ((text.size() - prefix.size()) % 2, 0u);
}

TEST_F(SyncSplashModelTest, SpanishHasItsOwnWords) {
  I18N.setLanguage(Language::ES);
  start();
  EXPECT_STREQ(page.title(), "Poniéndose al día");
  EXPECT_EQ(lines(page)[1], "empty Tu posición en Jane Eyre");
  EXPECT_STREQ(page.footer(), "Pulsa encendido para omitir");
}

}  // namespace
