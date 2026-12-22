// The "Syncing device" page and its question box (SV2-23), drawn with the real fonts and a recording renderer.
#include <GfxRenderer.h>
#include <I18n.h>
#include <gtest/gtest.h>
#include <stdlib.h>
#include <time.h>

#include <algorithm>
#include <string>
#include <vector>

#include "MappedInputManager.h"
#include "readingstats/StatsMath.h"
#include "readingstats/ui/AskBox.h"
#include "readingstats/ui/SyncSplashModel.h"
#include "readingstats/ui/SyncSplashView.h"

namespace {

using readingstats::AskBox;
using readingstats::SyncSplashModel;
using Answer = AskBox::Answer;
using Button = MappedInputManager::Button;
using Box = GfxRenderer::Box;
using Fill = GfxRenderer::Fill;

struct Screen {
  int width, height;
};
constexpr Screen kPortrait[] = {{480, 800}, {528, 792}};
constexpr Screen kAll[] = {{480, 800}, {528, 792}, {800, 480}};
constexpr Language kLanguages[] = {Language::EN, Language::ES};
constexpr int kHints = 40;
constexpr int64_t kReadAt = 1781475240;  // 2026-06-14 22:14 UTC

bool inside(const Box& inner, const Box& outer) {
  return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width &&
         inner.y + inner.height <= outer.y + outer.height;
}
bool overlap(const Box& a, const Box& b) {
  return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}
std::vector<std::string> textsOf(const GfxRenderer& renderer) {
  std::vector<std::string> out;
  for (const auto& text : renderer.texts) out.push_back(text.text);
  return out;
}
bool has(const std::vector<std::string>& texts, const std::string& text) {
  return std::find(texts.begin(), texts.end(), text) != texts.end();
}

class SyncSplashDrawTest : public ::testing::Test {
 protected:
  AskBox box;
  AskBox::Question question{.here = 0.38f, .there = 0.44f, .readAt = kReadAt};

  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    I18N.setLanguage(Language::EN);
    question.today = StatsMath::today(kReadAt) + 1;
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  // Portrait has the button hints below, landscape beside.
  void open(const GfxRenderer& renderer) {
    const bool wide = renderer.getScreenWidth() > renderer.getScreenHeight();
    box.open(renderer,
             {0, 0, renderer.getScreenWidth() - (wide ? kHints : 0), renderer.getScreenHeight() - (wide ? 0 : kHints)},
             question);
    renderer.clearScreen();
    box.render(renderer);
  }
  std::vector<std::string> texts() {
    const GfxRenderer renderer(480, 800);
    open(renderer);
    return textsOf(renderer);
  }
  Answer input(const MappedInputManager& frame, const bool expectRedraw = false) {
    bool redraw = false;
    const Answer answer = box.handleInput(frame, redraw);
    EXPECT_EQ(redraw, expectRedraw);
    return answer;
  }
};

TEST_F(SyncSplashDrawTest, ThePageFitsInPortraitWithTheLongestTexts) {
  for (const Screen screen : kPortrait) {
    for (const Language language : kLanguages) {
      I18N.setLanguage(language);
      const GfxRenderer renderer(screen.width, screen.height);
      SyncSplashModel page;
      page.start(true, true, "The Strange Case of Dr Jekyll and Mr Hyde and Other Very Long Tales");
      wakeSync::Continuation continuation;
      continuation.localPercentage = 0.9941f;
      continuation.remote.percentage = 0.9949f;
      page.moved(continuation);
      syncProcess::Report report;
      report.outcome = syncProcess::Outcome::NO_WIFI;
      page.finish(report);
      drawSyncSplash(renderer, page);

      ASSERT_EQ(renderer.images.size(), 1u);
      ASSERT_EQ(renderer.texts.size(), 6u);
      std::vector<Box> drawn = renderer.images;
      for (const auto& text : renderer.texts) drawn.push_back(text.box);
      for (size_t i = 0; i < drawn.size(); i++) {
        EXPECT_TRUE(inside(drawn[i], {0, 0, screen.width, screen.height})) << i;
        for (size_t j = 0; j < i; j++) EXPECT_FALSE(overlap(drawn[i], drawn[j])) << i << " over " << j;
      }
      for (const size_t i : {size_t{0}, size_t{4}, size_t{5}}) {
        EXPECT_EQ(renderer.texts[i].text.find("\xe2\x80\xa6"), std::string::npos) << renderer.texts[i].text;
      }
    }
  }
}

TEST_F(SyncSplashDrawTest, EachMarkLooksDifferentAndALateNoteMovesNothing) {
  const GfxRenderer renderer(480, 800);
  SyncSplashModel page;
  page.start(true, true, "Jane Eyre");
  splashSync::Result result;
  result.bookLineHidden = false;
  result.report.steps[0].status = syncProcess::Status::DONE;
  result.report.steps[1].status = syncProcess::Status::RUNNING;
  ASSERT_TRUE(page.stepChanged(syncProcess::StepId::STATS_UP, result, true));
  drawSyncSplash(renderer, page);
  EXPECT_EQ(renderer.lines.size(), 2u) << "one tick";
  ASSERT_EQ(renderer.shapes.size(), 2u);
  EXPECT_EQ(renderer.shapes[0].fill, Fill::Outline) << "the book waits";
  EXPECT_EQ(renderer.shapes[1].fill, Fill::Black) << "the statistics run";
  const int statisticsY = renderer.shapes[1].y;

  page.moved(result.continuation);
  drawSyncSplash(renderer, page);
  EXPECT_EQ(renderer.shapes.back().y, statisticsY);
}

TEST_F(SyncSplashDrawTest, TheBoxNamesBothPositions) {
  EXPECT_EQ(texts(), (std::vector<std::string>{"You read further", "Continue at 44%", "Last read yesterday, 22:14",
                                               "Stay at 38%", "Where you left it here"}));
}

TEST_F(SyncSplashDrawTest, TwoPositionsInOnePercentShowDecimals) {
  question.here = 0.4361f;
  question.there = 0.4389f;
  EXPECT_TRUE(has(texts(), "Continue at 43.89%"));
  EXPECT_TRUE(has(texts(), "Stay at 43.61%"));
}

TEST_F(SyncSplashDrawTest, TheTimeOfTheOtherPositionFollowsTheClock) {
  question.twelveHour = true;
  EXPECT_TRUE(has(texts(), "Last read yesterday, 10:14 PM"));
  question.today -= 1;
  EXPECT_TRUE(has(texts(), "Last read today, 10:14 PM"));
  question.today += 7;
  EXPECT_TRUE(has(texts(), "Last read June 14, 2026"));
  question.today = StatsMath::NO_DAY;
  EXPECT_TRUE(has(texts(), "Last read June 14, 2026")) << "the clock has no time";
  question.readAt = 0;
  EXPECT_EQ(texts().size(), 4u) << "no note without a time";
}

TEST_F(SyncSplashDrawTest, TheBoxFitsEveryScreen) {
  question.today = StatsMath::NO_DAY;  // the longest note
  for (const Screen screen : kAll) {
    for (const Language language : kLanguages) {
      I18N.setLanguage(language);
      const GfxRenderer renderer(screen.width, screen.height);
      open(renderer);
      // The frame of the box, then the selection and the frames of the two options.
      ASSERT_EQ(renderer.shapes.size(), 4u);
      const Box& frame = renderer.shapes[0];
      EXPECT_TRUE(inside(frame, {0, 0, screen.width, screen.height}));
      const Box& first = renderer.shapes[2];
      const Box& second = renderer.shapes[3];
      EXPECT_TRUE(inside(first, frame));
      EXPECT_TRUE(inside(second, frame));
      EXPECT_FALSE(overlap(first, second));
      for (const auto& text : renderer.texts) {
        EXPECT_TRUE(inside(text.box, &text == &renderer.texts[0] ? frame
                                     : overlap(text.box, first)  ? first
                                                                 : second))
            << text.text;
      }
    }
  }
}

TEST_F(SyncSplashDrawTest, ButtonsSelectAndAnswer) {
  EXPECT_EQ(input({.released = Button::Confirm}), Answer::NONE) << "closed";
  const GfxRenderer renderer(480, 800);
  open(renderer);
  EXPECT_EQ(input({}), Answer::NONE);
  EXPECT_EQ(input({.released = Button::Confirm}), Answer::CONTINUE) << "the first choice is selected";
  EXPECT_EQ(input({.pressed = Button::NavNext}, true), Answer::NONE);
  EXPECT_EQ(input({.released = Button::Confirm}), Answer::STAY);
  EXPECT_EQ(input({.pressed = Button::NavPrevious}, true), Answer::NONE);
  EXPECT_EQ(input({.released = Button::Confirm}), Answer::CONTINUE);
  EXPECT_EQ(input({.released = Button::Back}), Answer::STAY);
  box.close();
  EXPECT_EQ(input({.released = Button::Back}), Answer::NONE);
}

TEST_F(SyncSplashDrawTest, TouchAnswersOnAnOptionAndLeavesOutsideTheBox) {
  const GfxRenderer renderer(480, 800);
  open(renderer);
  const auto middle = [](const Box& area) { return std::pair{area.x + area.width / 2, area.y + area.height / 2}; };
  const Box frame = renderer.shapes[0];
  const auto first = middle(renderer.shapes[2]);
  const auto second = middle(renderer.shapes[3]);
  EXPECT_EQ(input({.touched = second}, true), Answer::NONE) << "a finger on an option selects it";
  EXPECT_EQ(input({.touched = second}), Answer::NONE);
  EXPECT_EQ(input({.tapped = second}), Answer::STAY);
  EXPECT_EQ(input({.tapped = first}), Answer::CONTINUE);
  EXPECT_EQ(input({.tapped = std::pair{frame.x + 5, frame.y + 5}}), Answer::NONE) << "the title";
  EXPECT_EQ(input({.tapped = std::pair{frame.x + 5, frame.y - 5}}), Answer::STAY);
}

}  // namespace
