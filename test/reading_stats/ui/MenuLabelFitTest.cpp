#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>

#include "EpdFont.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"

// Spanish labels of every menu row fit the row width without truncation.

namespace {

struct ThemeRow {
  int listInset;
  int listSidePadding;
  int listScrollWidth;
};

// Narrowest portrait width: X4 and X4 Pro are 800x480 (BoardConfig.h:1074-1076, 2044-2048),
// X3 is 792x528 (BoardConfig.h:1111-1115), so the limit is 480.
constexpr int kNarrowestPortraitWidth = 480;
// List metrics per theme: BaseTheme.h:173-176, LyraTheme.h:24-27, RoundedRaffTheme.h:23-26.
constexpr ThemeRow kThemes[] = {{0, 20, 4}, {20, 8, 4}, {20, 20, 4}};

int narrowestRowWidth() {
  int narrowest = kNarrowestPortraitWidth;
  for (const ThemeRow& t : kThemes) {
    narrowest =
        std::min(narrowest, kNarrowestPortraitWidth - 2 * t.listInset - 2 * t.listSidePadding - t.listScrollWidth);
  }
  return narrowest;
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

int textWidth(const EpdFontData& data, const std::string& text) {
  const EpdFont font(&data);
  int w = 0, h = 0;
  font.getTextDimensions(text.c_str(), &w, &h);
  return w;
}

TEST(MenuLabelFitTest, SpanishLabelsOfEveryMenuRowFitWithoutTruncation) {
  const char* const rowKeys[] = {"STR_RS_SCOPE_THIS_DEVICE", "STR_RS_SCOPE_ALL_DEVICES", "STR_RS_RHYTHM",
                                 "STR_RS_FINISHED_BOOKS", "STR_RS_SLEEP_ROW"};
  // The sleep row has no value yet (SleepOptionRow::value). When it gets one,
  // subtract the widest value and its gap from the budget for that row.
  const int budget = narrowestRowWidth();
  for (const char* language : {"spanish", "english"}) {
    for (const char* key : rowKeys) {
      const std::string text = translation(language, key);
      ASSERT_FALSE(text.empty()) << language << " " << key;
      // Bold is the widest title style (RoundedRaffTheme.h:28).
      const int width = textWidth(ubuntu_12_bold, text);
      EXPECT_LE(width, budget) << language << " " << key << ": " << text << " = " << width << " px";
      std::printf("%s %s = %d px (budget %d)\n", language, key, width, budget);
    }
    const std::string subtitle = translation(language, "STR_RS_NEEDS_CLOCK");
    ASSERT_FALSE(subtitle.empty()) << language;
    const int width = textWidth(ubuntu_10_regular, subtitle);
    EXPECT_LE(width, budget) << language << " STR_RS_NEEDS_CLOCK = " << width << " px";
    std::printf("%s STR_RS_NEEDS_CLOCK = %d px (budget %d)\n", language, width, budget);
  }
}

}  // namespace
