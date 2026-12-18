#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "EpdFont.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"

// Spanish and English labels of the Reading Rhythm screen fit without truncation.

namespace {

// Narrowest portrait width (BoardConfig.h: X3 is 528x792, X4 480x800) minus the
// content side padding of 20 on both sides, the same in every theme.
constexpr int kContentWidth = 480 - 2 * 20;
constexpr int kRowGap = 16;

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

void expectFits(const char* language, const char* key, const EpdFontData& font, const std::string& text, int budget) {
  const int width = textWidth(font, text);
  EXPECT_LE(width, budget) << language << " " << key << ": " << text << " = " << width << " px";
  std::printf("%s %s = %d px (budget %d)\n", language, key, width, budget);
}

TEST(RhythmLabelFitTest, ReaderTypeHeadingsFit) {
  for (const char* language : {"spanish", "english"}) {
    for (const char* key :
         {"STR_RS_READER_MORNING", "STR_RS_READER_AFTERNOON", "STR_RS_READER_EVENING", "STR_RS_READER_NIGHT"}) {
      const std::string text = translation(language, key);
      ASSERT_FALSE(text.empty()) << language << " " << key;
      expectFits(language, key, ubuntu_12_bold, text, kContentWidth);
    }
  }
}

TEST(RhythmLabelFitTest, TimeOfDayRowsFit) {
  struct Bucket {
    const char* key;
    const char* range;
  };
  // Hour ranges as StatsMath::timeOfDay counts them; en dash is U+2013.
  const Bucket buckets[] = {
      {"STR_RS_MORNING", "6–12"}, {"STR_RS_AFTERNOON", "12–18"}, {"STR_RS_EVENING", "18–24"}, {"STR_RS_NIGHT", "0–6"}};
  for (const char* language : {"spanish", "english"}) {
    for (const Bucket& b : buckets) {
      const std::string name = translation(language, b.key);
      ASSERT_FALSE(name.empty()) << language << " " << b.key;
      const std::string label = name + " " + b.range;
      const int labelWidth = textWidth(ubuntu_12_regular, label);
      const int valueWidth = textWidth(ubuntu_12_regular, "100%");
      const int total = labelWidth + kRowGap + valueWidth;
      EXPECT_LE(total, kContentWidth) << language << " " << b.key << ": " << label << " = " << labelWidth << " + "
                                      << valueWidth << " px";
      std::printf("%s %s row = %d + %d + %d px (budget %d)\n", language, label.c_str(), labelWidth, kRowGap, valueWidth,
                  kContentWidth);
    }
  }
}

TEST(RhythmLabelFitTest, HeadingsFit) {
  for (const char* language : {"spanish", "english"}) {
    for (const char* key : {"STR_RS_LAST_12_WEEKS", "STR_RS_TIME_OF_DAY", "STR_RS_DAY_OF_WEEK"}) {
      const std::string text = translation(language, key);
      ASSERT_FALSE(text.empty()) << language << " " << key;
      expectFits(language, key, ubuntu_12_bold, text, kContentWidth);
    }
  }
}

TEST(RhythmLabelFitTest, StreakLineFits) {
  for (const char* language : {"spanish", "english"}) {
    std::string text = translation(language, "STR_RS_STREAK_BEST");
    ASSERT_FALSE(text.empty()) << language;
    // Two %u, both replaced by the widest value.
    for (size_t pos; (pos = text.find("%u")) != std::string::npos;) text.replace(pos, 2, "9999");
    expectFits(language, "STR_RS_STREAK_BEST", ubuntu_10_regular, text, kContentWidth);
  }
}

TEST(RhythmLabelFitTest, WeekdayLabelsFitTheirColumn) {
  const int budget = kContentWidth / 7 - 4;
  for (const char* language : {"spanish", "english"}) {
    for (int d = 1; d <= 7; ++d) {
      const std::string key = "STR_RS_WEEKDAY_" + std::to_string(d);
      const std::string text = translation(language, key);
      ASSERT_FALSE(text.empty()) << language << " " << key;
      expectFits(language, key.c_str(), ubuntu_8_regular, text, budget);
    }
  }
}

}  // namespace
