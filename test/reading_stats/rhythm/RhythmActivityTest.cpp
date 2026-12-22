#include <GfxRenderer.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "MappedInputManager.h"
#include "RhythmActivity.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "fontIds.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsSource.h"

// The real RhythmActivity and PagedStatsView over stub input, activity stack and renderer
// (stubs/). The data sources and the bar chart below are fakes the tests set.

namespace {

constexpr int32_t kToday = 9841;  // 2026-12-11, a Friday
constexpr char kChart[] = "<bar chart>";

localStats::Today fakeToday;
StatsSource::View fakeView;
readingstats::BarChartData drawnChart;

const EpdFontData& fontData(const int fontId, const EpdFontFamily::Style style) {
  if (fontId == UI_10_FONT_ID) return ubuntu_10_regular;
  return style == EpdFontFamily::BOLD ? ubuntu_12_bold : ubuntu_12_regular;
}

}  // namespace

int GfxRenderer::getLineHeight(const int fontId) const { return fontData(fontId, EpdFontFamily::REGULAR).advanceY; }

int GfxRenderer::getTextWidth(const int fontId, const char* text, const EpdFontFamily::Style style) const {
  int w = 0;
  int h = 0;
  EpdFont(&fontData(fontId, style)).getTextDimensions(text, &w, &h);
  return w;
}

localStats::Today localStats::today() { return fakeToday; }
bool localStats::load(StatsCache::Summary& out) {
  out.sessions = fakeView.sessions;
  return true;
}
StatsCache::UpdateResult StatsCache::update() { return UpdateResult::UNCHANGED; }
void StatsSource::load(const StatsCache::Summary&, int32_t, View& out) { out = fakeView; }
void readingstats::BarChart::draw(GfxRenderer& renderer, int, int, int, int, const BarChartData& data) {
  drawnChart = data;
  renderer.drawText(0, 0, 0, kChart);
}
// PagedStatsView links it; Reading Rhythm has no progress bar.
void readingstats::BarChart::drawProgress(GfxRenderer&, int, int, int, int, uint8_t) { FAIL(); }

namespace {

using Button = MappedInputManager::Button;
using Frame = std::vector<std::string>;

class StubCaller final : public Activity {
 public:
  StubCaller(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Caller", renderer, mappedInput) {}
  void render(RenderLock&&) override {
    renderer.clearScreen();
    renderer.drawText(0, 0, 0, "caller");
  }
};

class RhythmActivityTest : public testing::Test {
 protected:
  GfxRenderer renderer;
  MappedInputManager input;

  void SetUp() override {
    I18N.setLanguage(Language::EN);
    fakeToday = {kToday, timeState::State::Trusted};
    drawnChart = {};
    fakeView = {};
    fakeView.sessions = 9;
    fakeView.readingDays = 77;
    fakeView.hasDays = true;
    const uint32_t tod[] = {1400, 2200, 5200, 1200};
    std::copy(std::begin(tod), std::end(tod), fakeView.days.tod);
    for (uint32_t i = 0; i < 7; ++i) fakeView.days.dow[i] = (i + 1) * 600;
    std::fill(std::begin(fakeView.days.calendar), std::end(fakeView.days.calendar), 1);
    fakeView.days.currentStreak = 55;
    fakeView.days.longestStreak = 66;
  }

  void TearDown() override { activities = {}; }

  void open() {
    activities = {};
    activities.open(std::make_unique<StubCaller>(renderer, input));
    activities.open(RhythmActivity::create(renderer, input));
  }

  void press(const Button button) {
    input.pressed = button;
    activities.step();
    input.pressed.reset();
  }

  // Opens the screen and flips down to its last page. One frame per page.
  Frame firstFrame() {
    open();
    return renderer.frame;
  }
  std::vector<Frame> pages() {
    std::vector<Frame> out{firstFrame()};
    for (int before = renderer.frames; out.size() < 10; before = renderer.frames) {
      press(Button::NavNext);
      if (renderer.frames == before) break;  // no page below
      out.push_back(renderer.frame);
    }
    return out;
  }

  static bool has(const Frame& frame, const std::string& text) {
    return std::find(frame.begin(), frame.end(), text) != frame.end();
  }
};

// Before, a page for the 12-week grid followed these: 2 pages in portrait.
TEST_F(RhythmActivityTest, PortraitIsOnePageWithBothCharts) {
  const auto shown = pages();
  ASSERT_EQ(1u, shown.size());
  EXPECT_EQ((Frame{"Reading Rhythm", tr(STR_RS_READER_EVENING), "52% of your reading happens 18:00–24:00",
                   "Time of Day", "Morning 6–12", "14%", "Afternoon 12–18", "22%", "Evening 18–24", "52%", "Night 0–6",
                   "12%", "Day of Week", kChart, tr(STR_BACK)}),
            shown[0]);
}

TEST_F(RhythmActivityTest, LandscapeEndsWithTheDayOfWeekChart) {
  std::swap(renderer.width, renderer.height);
  const auto shown = pages();
  ASSERT_EQ(2u, shown.size());
  EXPECT_TRUE(has(shown[0], "Time of Day"));
  EXPECT_FALSE(has(shown[0], kChart));
  EXPECT_TRUE(has(shown[0], tr(STR_DIR_DOWN)));
  EXPECT_TRUE(has(shown[1], kChart));
  EXPECT_FALSE(has(shown[1], tr(STR_DIR_DOWN)));
}

TEST_F(RhythmActivityTest, DayOfWeekChartShowsTheSummedMinutes) {
  open();
  ASSERT_EQ(7, drawnChart.count);
  for (uint32_t i = 0; i < 7; ++i) EXPECT_EQ((i + 1) * 10, drawnChart.values[i]) << i;
  EXPECT_STREQ(tr(STR_RS_WEEKDAY_1), drawnChart.labels[0]);
  EXPECT_STREQ(tr(STR_RS_WEEKDAY_7), drawnChart.labels[6]);
  EXPECT_EQ(4, drawnChart.todayIndex);  // Friday
}

TEST_F(RhythmActivityTest, TheScopeChangesNothingAndIsNeverNamed) {
  fakeView.scope = StatsSource::Scope::THIS_DEVICE;
  const auto local = pages();
  fakeView.scope = StatsSource::Scope::ALL_DEVICES;
  fakeView.otherDevices = 2;
  EXPECT_EQ(local, pages());
  for (const Frame& frame : local) {
    EXPECT_FALSE(has(frame, tr(STR_RS_SCOPE_THIS_DEVICE)));
    EXPECT_FALSE(has(frame, tr(STR_RS_SCOPE_ALL_DEVICES)));
  }
}

TEST_F(RhythmActivityTest, AnEstimatedDateAddsItsNote) {
  fakeToday.state = timeState::State::Estimated;
  EXPECT_TRUE(has(firstFrame(), tr(STR_RS_ESTIMATED_NOTE)));
}

TEST_F(RhythmActivityTest, WithoutSessionsOnlyTheStateMessageShows) {
  fakeView.sessions = 0;
  const auto shown = pages();
  ASSERT_EQ(1u, shown.size());
  EXPECT_FALSE(has(shown[0], "Time of Day"));
  EXPECT_FALSE(has(shown[0], kChart));
}

TEST_F(RhythmActivityTest, BackReturnsToTheCaller) {
  open();
  ASSERT_EQ(2u, activities.stack.size());
  press(Button::Back);  // the press alone does nothing
  ASSERT_EQ(2u, activities.stack.size());
  input.released = Button::Back;
  activities.step();
  ASSERT_EQ(1u, activities.stack.size());
  EXPECT_EQ(Frame{"caller"}, renderer.frame);
}

}  // namespace
