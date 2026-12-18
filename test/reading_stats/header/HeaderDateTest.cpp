#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <string>

#include "EpdFont.h"
#include "builtinFonts/ubuntu_8_regular.h"
#include "readingstats/HeaderDate.h"

namespace {

using HeaderDate::fitsCentered;
using HeaderDate::kGap;
using HeaderDate::shouldShow;
using HeaderDate::StripLayout;

TEST(HeaderDateShowTest, OnlyShownWhenClockSettingBoardClockAndClockTextAllHold) {
  for (int bits = 0; bits < 8; ++bits) {
    const bool clockShowInHeader = bits & 4;
    const bool clockAvailable = bits & 2;
    const bool clockDrawn = bits & 1;
    EXPECT_EQ(shouldShow(clockShowInHeader, clockAvailable, clockDrawn), bits == 7)
        << "clockShowInHeader=" << clockShowInHeader << " clockAvailable=" << clockAvailable
        << " clockDrawn=" << clockDrawn;
  }
}

TEST(HeaderDateShowTest, HiddenWhenClockSettingIsOff) { EXPECT_FALSE(shouldShow(false, true, true)); }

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

}  // namespace
