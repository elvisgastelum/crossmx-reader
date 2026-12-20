#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

#include "EpdFont.h"
#include "Utf8.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/HeaderDate.h"

namespace {

using HeaderDate::fitsCentered;
using HeaderDate::kGap;
using HeaderDate::shouldShow;
using HeaderDate::StripLayout;

TEST(HeaderDateShowTest, ShownWithTheSettingAndADateWhenTheShownClockWasDrawn) {
  struct Row {
    bool setting, date, clockShown, clockDrawn, expected;
  };
  const Row rows[] = {
      {true, true, true, true, true},      // hour and date
      {true, true, false, false, true},    // hour hidden: the date alone
      {true, true, true, false, false},    // the hour should show but the theme set no clock text
      {true, true, false, true, true},     // a drawn clock text never hides the date
      {true, false, true, true, false},    // no date known
      {true, false, false, false, false},  // never synced
      {false, true, true, true, false},    // header setting off
      {false, true, false, false, false},
  };
  for (const Row& r : rows) {
    EXPECT_EQ(shouldShow(r.setting, r.date, r.clockShown, r.clockDrawn), r.expected)
        << "setting=" << r.setting << " date=" << r.date << " clockShown=" << r.clockShown
        << " clockDrawn=" << r.clockDrawn;
  }
}

// The inputs of shouldShow are the ClockDisplay predicates; a hidden hour leaves the date alone on the strip.
TEST(HeaderDateShowTest, DateFollowsTheClockDisplayPredicates) {
  using timeState::Info;
  using timeState::State;
  const auto date = [](bool chip, const Info& info) {
    const bool clockShown = clockDisplay::shouldShowTime(chip, info);
    return shouldShow(true, clockDisplay::shouldShowDate(chip, info.state), clockShown, clockShown);
  };
  EXPECT_TRUE(date(false, Info{State::Trusted, 1}));
  EXPECT_TRUE(date(false, Info{State::Estimated, 1}));  // after a power-off: date without the hour
  EXPECT_FALSE(date(false, Info{State::NeverSynced, 0}));
  EXPECT_TRUE(date(true, Info{State::NeverSynced, 0}));  // chip boards unchanged
}

TEST(HeaderDateShowTest, HiddenWhenClockSettingIsOff) { EXPECT_FALSE(shouldShow(false, true, true, true)); }

// Strip 0..480, clock ends at 60, battery starts at 420; the date is 200 wide so it starts at 140.
constexpr StripLayout kStrip{0, 480, 60, 420};

TEST(HeaderDateFitTest, FitsBetweenClockAndBattery) { EXPECT_TRUE(fitsCentered(kStrip, 200)); }

TEST(HeaderDateFitTest, OverlapsClock) {
  const StripLayout wideClock{0, 480, 200, 420};
  EXPECT_FALSE(fitsCentered(wideClock, 200));
}

TEST(HeaderDateFitTest, OverlapsBattery) {
  const StripLayout wideBattery{0, 480, 60, 300};
  EXPECT_FALSE(fitsCentered(wideBattery, 200));
}

TEST(HeaderDateFitTest, ExactBoundaryFits) {
  // Start at 140 == clockEnd + kGap, end at 340 == batteryStart - kGap.
  const StripLayout tight{0, 480, 140 - kGap, 340 + kGap};
  EXPECT_TRUE(fitsCentered(tight, 200));
  const StripLayout oneOver{0, 480, 140 - kGap + 1, 340 + kGap};
  EXPECT_FALSE(fitsCentered(oneOver, 200));
  const StripLayout oneOverRight{0, 480, 140 - kGap, 340 + kGap - 1};
  EXPECT_FALSE(fitsCentered(oneOverRight, 200));
}

// Reads KEY: "value" from a translation file.
std::string translation(const std::string& language, const std::string& key) {
  std::ifstream in(std::string(REPO_ROOT_DIR) + "/lib/I18n/translations/" + language + ".yaml");
  std::string line;
  const std::string prefix = key + ": \"";
  while (std::getline(in, line)) {
    if (line.rfind(prefix, 0) == 0 && line.size() > prefix.size() && line.back() == '"') {
      return line.substr(prefix.size(), line.size() - prefix.size() - 1);
    }
  }
  return "";
}

int textWidth(const std::string& text) {
  const EpdFont font(&ubuntu_8_regular);
  int w = 0, h = 0;
  font.getTextDimensions(text.c_str(), &w, &h);
  return w;
}

std::string replaceAll(std::string s, const std::string& token, const std::string& value) {
  for (size_t pos = s.find(token); pos != std::string::npos; pos = s.find(token, pos + value.size())) {
    s.replace(pos, token.size(), value);
  }
  return s;
}

// Widest long date of a language: widest month name, widest two-digit day, year 2026.
std::string widestDate(const std::string& language) {
  const std::string tmpl = translation(language, "STR_RS_DATE_LONG");
  std::string widest;
  int widestWidth = -1;
  for (int month = 1; month <= 12; ++month) {
    const std::string name = translation(language, "STR_RS_MONTH_" + std::to_string(month));
    for (const char* day : {"28", "30", "23", "22"}) {
      std::string text = replaceAll(replaceAll(replaceAll(tmpl, "{month}", name), "{day}", day), "{year}", "2026");
      const int w = textWidth(text);
      if (w > widestWidth) {
        widestWidth = w;
        widest = text;
      }
    }
  }
  return widest;
}

TEST(HeaderDateFitTest, WidestLongDatesFitOnNarrowestHeader) {
  // Narrowest portrait width is 480 (X4: BoardConfig.h:1074-1076). Inset is
  // HEADER_STATUS_EDGE_INSET (BaseTheme.h:292); the corner adjustment is ignored.
  constexpr int kWidth = 480;
  constexpr int kInset = 22;
  // 12-hour clock "%d:%02d %s" (HalClock.cpp:81) is the widest form; 24-hour is "23:59".
  const int clockWidth = std::max(
      {textWidth("12:59 PM"), textWidth("12:59 AM"), textWidth("10:59 PM"), textWidth("10:59 AM"), textWidth("23:59")});
  // Battery glyph 16 + 2, label gap 4 (BaseTheme.h:319), widest label "100%".
  const int batteryWidth = 16 + 2 + 4 + textWidth("100%");
  const StripLayout base{0, kWidth, kInset + clockWidth, kWidth - kInset - batteryWidth};
  RecordProperty("clockWidth", clockWidth);
  RecordProperty("batteryWidth", batteryWidth);
  std::printf("clock %d px, battery %d px, free %d..%d\n", clockWidth, batteryWidth, base.clockEnd + kGap,
              base.batteryStart - kGap);

  for (const char* language : {"spanish", "english"}) {
    const std::string date = widestDate(language);
    ASSERT_FALSE(date.empty()) << language;
    const int width = textWidth(date);
    SCOPED_TRACE(std::string(language) + ": " + date + " = " + std::to_string(width) + " px");
    RecordProperty(std::string(language) + "DateWidth", width);
    std::printf("%s \"%s\" = %d px\n", language, date.c_str(), width);
    EXPECT_TRUE(fitsCentered(base, width));
  }
  EXPECT_TRUE(fitsCentered(base, textWidth("September 30, 2026")));
}

// Lowest ink row of `text` below the baseline, and highest ink row above it.
struct InkRows {
  int above = 0;
  int below = 0;
};

InkRows inkRows(const EpdFont& font, const std::string& text) {
  InkRows rows;
  const char* p = text.c_str();
  while (*p) {
    const uint32_t cp = utf8NextCodepoint(reinterpret_cast<const unsigned char**>(&p));
    EpdGlyph scratch{};
    const EpdGlyph* glyph = font.getGlyph(cp, scratch);
    if (glyph == nullptr || glyph->height == 0) continue;
    rows.above = std::max(rows.above, static_cast<int>(glyph->top));
    rows.below = std::max(rows.below, static_cast<int>(glyph->height) - glyph->top);
  }
  return rows;
}

// First integer assigned to `name` in a repository source file, or -1.
int sourceValue(const std::string& path, const std::string& name) {
  std::ifstream in(std::string(REPO_ROOT_DIR) + "/" + path);
  const std::regex pattern(std::regex_replace(name, std::regex(R"([.])"), R"(\.)") + R"(\s*=\s*(-?\d+))");
  std::string line;
  std::smatch match;
  while (std::getline(in, line)) {
    if (std::regex_search(line, match, pattern)) return std::stoi(match[1]);
  }
  return -1;
}

TEST(HeaderDateIconRowTest, LibraryTouchIconsSitBelowTheDateOnEveryTheme) {
  // The Library header's back, search and refresh buttons share the band with
  // the date. They draw in the content row below the status strip, so the
  // date only needs the clock/battery fit check. The constants are read from
  // the theme sources; the formulas copy BaseTheme::applyHeaderStatus
  // (BaseTheme.cpp:366-394), fui::header's button placement (header.h:172-176,
  // 200-201) and HeaderDate::draw's baseline (HeaderDate.cpp:45-47).
  const std::string base = "src/components/themes/BaseTheme";
  const int kStrip = sourceValue(base + ".h", "HEADER_STATUS_HEIGHT");
  const int kStatusTop = sourceValue(base + ".h", "HEADER_STATUS_TOP");
  const int kButton = sourceValue(base + ".cpp", "headerButtonSize");
  constexpr int kIcon = 32;  // icon_header_back_32, icon_search_32, icon_refresh_cw_32
  ASSERT_GT(kStrip, 0);
  ASSERT_GT(kStatusTop, 0);
  ASSERT_GT(kButton, 0);
  struct Theme {
    const char* path;
    int topPadding;
    int batteryBarHeight;
    int headerHeight;
  };
  std::vector<Theme> themes;
  for (const char* path : {"src/components/themes/BaseTheme.h", "src/components/themes/lyra/LyraTheme.h",
                           "src/components/themes/roundedraff/RoundedRaffTheme.h"}) {
    themes.push_back({path, sourceValue(path, ".topPadding"), sourceValue(path, ".batteryBarHeight"),
                      sourceValue(path, ".headerHeight")});
  }
  for (const Theme& theme : themes) {
    ASSERT_GE(theme.topPadding, 0) << theme.path;
    ASSERT_GT(theme.batteryBarHeight, 0) << theme.path;
    ASSERT_GT(theme.headerHeight, 0) << theme.path;
  }

  // Title font UI_12 (UIScale.h:22) is ubuntu_12_regular (main.cpp:135); its
  // line height is advanceY (GfxRenderer::getLineHeight).
  const EpdFont title(&ubuntu_12_regular);
  EpdGlyph capScratch{};
  const EpdGlyph* capital = title.getGlyph('H', capScratch);
  ASSERT_NE(capital, nullptr);
  const int advanceY = title.data->advanceY;
  const int drop2 = 2 * (title.data->ascender - capital->top) + capital->height - advanceY;
  const int opticalDrop = (drop2 * advanceY + advanceY) / (2 * advanceY);

  // The date shares the clock's baseline: the clock ink is centered on the strip.
  const EpdFont status(&ubuntu_8_regular);
  const InkRows clock = inkRows(status, "12:59 PM");
  const int clockInkHeight = clock.above + clock.below;
  const int baseline = (kStrip - clockInkHeight) / 2 + clock.above;
  int dateBottom = 0;
  for (const char* language : {"spanish", "english"}) {
    for (int month = 1; month <= 12; ++month) {
      const std::string tmpl = translation(language, "STR_RS_DATE_LONG");
      const std::string name = translation(language, "STR_RS_MONTH_" + std::to_string(month));
      ASSERT_FALSE(name.empty()) << language << " month " << month;
      const std::string date =
          replaceAll(replaceAll(replaceAll(tmpl, "{month}", name), "{day}", "30"), "{year}", "2026");
      dateBottom = std::max(dateBottom, baseline + inkRows(status, date).below);
    }
  }

  for (const Theme& theme : themes) {
    const int shift = kStatusTop - theme.topPadding;
    const int actionOffsetY =
        theme.batteryBarHeight + (theme.headerHeight - theme.batteryBarHeight - kButton) / 2 - 4 + opticalDrop - shift;
    // Buttons start at band.y + 4 + actionOffsetY; the icon centers in the button.
    const int iconTop = 4 + actionOffsetY + (kButton - kIcon) / 2;
    std::printf("%s: date ink ends at %d, icons start at %d\n", theme.path, dateBottom, iconTop);
    EXPECT_LT(dateBottom, iconTop) << theme.path;
  }
}

}  // namespace
