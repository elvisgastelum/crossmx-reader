#include <HalStorage.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>

#include "components/UITheme.h"
#include "readingstats/LocalStats.h"
#include "readingstats/ui/BookStatsActivity.h"
#include "readingstats/ui/TimelineActivity.h"

// The real Timeline screen over a session log: its states, keys, taps and what Select opens.

namespace {

constexpr int32_t kToday = 9847;  // 2026-12-17, a Thursday
localStats::Today g_today;
int32_t g_heldFrom = StatsMath::NO_DAY;
std::string g_opened;  // the document Book Stats was opened with

}  // namespace

localStats::Today localStats::today() { return g_today; }
localStats::Clock localStats::clockNow() { return {}; }
int32_t localStats::oldestUndatedDay(const Clock&) { return g_heldFrom; }

std::unique_ptr<Activity> BookStatsActivity::createForDocument(GfxRenderer& renderer, MappedInputManager& input,
                                                               const char* document) {
  g_opened = document;
  return std::make_unique<Activity>("RsBookStats", renderer, input);
}

namespace {

using Button = MappedInputManager::Button;

std::string docOf(const int book) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032d", book);
  return doc;
}

std::string line(const int32_t day, const int book) {
  char out[220];
  const long long start = SessionLogReader::MIN_DATED_START + static_cast<long long>(day) * 86400 + 43200;
  std::snprintf(out, sizeof(out),
                "{\"doc\":\"%s\",\"start\":%lld,\"secs\":600,\"tz\":0,\"to\":4400,\"title\":\"Book %d\"}\n",
                docOf(book).c_str(), start, book);
  return out;
}

class TimelineActivityTest : public ::testing::Test {
 protected:
  GfxRenderer renderer{480, 800};
  MappedInputManager input;
  std::unique_ptr<Activity> screen;

  void SetUp() override {
    fake::reset();
    I18N.setLanguage(Language::EN);
    g_today = {kToday, timeState::State::Trusted};
    g_heldFrom = StatsMath::NO_DAY;
    g_opened.clear();
    Activity::finished = 0;
    ButtonNavigator::setMappedInputManager(input);
  }
  void open(const std::string& log) {
    if (!log.empty()) fake::add(SessionLogReader::LOG_PATH, log);
    screen = TimelineActivity::create(renderer, input);
    screen->onEnter();
    draw();
  }
  void draw() { screen->render(RenderLock{}); }
  // One frame with the input set, then one without it.
  void frame() {
    screen->loop();
    EXPECT_EQ(0, RenderLock::held);
    input = {};
    draw();
  }
  void press(const Button button) {
    input.pressed = button;
    frame();
  }
  void release(const Button button) {
    input.released = button;
    frame();
  }
  const GfxRenderer::Text* text(const std::string& wanted) const {
    const auto at = std::find_if(renderer.texts.begin(), renderer.texts.end(),
                                 [&wanted](const GfxRenderer::Text& text) { return text.text == wanted; });
    return at == renderer.texts.end() ? nullptr : &*at;
  }
};

TEST_F(TimelineActivityTest, SelectOpensTheSelectedBookAndBackLeaves) {
  open(line(kToday - 10, 3) + line(kToday, 1) + line(kToday, 2));
  EXPECT_NE(nullptr, text("Timeline"));
  EXPECT_NE(nullptr, text("Dec 14 to Dec 20"));
  EXPECT_EQ("Select", GUI.select);
  EXPECT_EQ("", GUI.up);
  EXPECT_EQ("Down", GUI.down);
  release(Button::Confirm);
  EXPECT_EQ(docOf(1), g_opened);
  press(Button::NavNext);
  release(Button::Confirm);
  EXPECT_EQ(docOf(2), g_opened);
  press(Button::NavNext);  // the week before
  EXPECT_NE(nullptr, text("Dec 7 to Dec 13"));
  EXPECT_EQ("Up", GUI.up);
  EXPECT_EQ("", GUI.down);
  release(Button::Confirm);
  EXPECT_EQ(docOf(3), g_opened);
  press(Button::NavPrevious);
  release(Button::Confirm);
  EXPECT_EQ(docOf(2), g_opened);
  release(Button::Back);
  EXPECT_EQ(1, Activity::finished);
}

TEST_F(TimelineActivityTest, TapsOpenBooksAndSwipesTurnPages) {
  open(line(kToday - 10, 3) + line(kToday, 1) + line(kToday, 2));
  ASSERT_NE(nullptr, text("Book 2"));
  input.tapY = text("Book 2")->box.y;
  frame();
  EXPECT_EQ(docOf(2), g_opened);
  g_opened.clear();
  ASSERT_NE(nullptr, text("No reading"));
  input.tapY = text("No reading")->box.y;
  frame();
  EXPECT_EQ("", g_opened);
  input.swipe = MappedInputManager::SwipeDir::Up;
  frame();
  EXPECT_NE(nullptr, text("Book 3"));
  input.swipe = MappedInputManager::SwipeDir::Down;
  frame();
  EXPECT_NE(nullptr, text("Book 1"));
}

TEST_F(TimelineActivityTest, TurningTheScreenKeepsTheSelectedBook) {
  std::string log;
  for (int book = 1; book <= 9; book++) log += line(kToday, book);
  open(log);
  for (int i = 0; i < 7; i++) press(Button::NavNext);
  renderer = GfxRenderer(800, 480);
  draw();
  EXPECT_NE(nullptr, text("Book 8"));
  release(Button::Confirm);
  EXPECT_EQ(docOf(8), g_opened);
}

TEST_F(TimelineActivityTest, WithoutReadingAMessageShows) {
  open("");
  EXPECT_EQ("", GUI.select);
  EXPECT_EQ("", GUI.down);
  std::string shown;
  for (const auto& part : renderer.texts) shown += part.text + " ";
  EXPECT_NE(std::string::npos, shown.find("No reading sessions yet."));
  for (const Button button : {Button::Confirm, Button::NavNext, Button::NavPrevious}) {
    input.pressed = button;
    input.released = button;
    frame();
  }
  EXPECT_EQ("", g_opened);

  g_today = {StatsMath::NO_DAY, timeState::State::NeverSynced};
  open("");
  shown.clear();
  for (const auto& part : renderer.texts) shown += part.text + " ";
  EXPECT_NE(std::string::npos, shown.find("Waiting for a first network or manual time."));
}

// Held sessions are not in the journal: their days must not read as days without reading.
TEST_F(TimelineActivityTest, HeldSessionsAreNamedInsteadOfNoReading) {
  g_today.state = timeState::State::Estimated;
  g_heldFrom = kToday - 1;
  open(line(kToday - 3, 1));
  EXPECT_NE(nullptr, text(tr(STR_RS_ESTIMATED_NOTE)));
  EXPECT_NE(nullptr, text(tr(STR_RS_HELD_HIDDEN)));
  EXPECT_EQ(2, std::count_if(renderer.texts.begin(), renderer.texts.end(),
                             [](const GfxRenderer::Text& text) { return text.text == "--"; }));
  EXPECT_NE(nullptr, text("No reading"));  // kToday - 2, before the held sessions

  fake::reset();
  open("");
  std::string shown;
  for (const auto& part : renderer.texts) shown += part.text + " ";
  EXPECT_NE(std::string::npos, shown.find("Sessions waiting for a date"));
  EXPECT_EQ(std::string::npos, shown.find("No reading sessions yet."));
}

TEST_F(TimelineActivityTest, TheEstimatedNoteFollowsTheTimeState) {
  open(line(kToday, 1));
  EXPECT_EQ(nullptr, text(tr(STR_RS_ESTIMATED_NOTE)));
  g_today.state = timeState::State::Estimated;
  open("");
  EXPECT_NE(nullptr, text(tr(STR_RS_ESTIMATED_NOTE)));
}

}  // namespace
