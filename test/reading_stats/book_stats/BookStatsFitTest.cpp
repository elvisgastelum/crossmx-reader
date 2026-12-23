#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdio>

#include "BookStatsModel.h"
#include "EpdFont.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"

// Daily bars and the Spanish chart headings and row labels on the narrowest body,
// with the device fonts (SMALL_FONT is ubuntu_8).

namespace {

using namespace readingstats;

constexpr int kBodyWidth = 480 - 2 * 20;

int textWidth(const EpdFontData& data, const char* text) {
  const EpdFont font(&data);
  int w = 0, h = 0;
  font.getTextDimensions(text, &w, &h);
  return w;
}

class BookStatsFitTest : public ::testing::Test {
 protected:
  void SetUp() override { I18N.setLanguage(Language::ES); }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

TEST_F(BookStatsFitTest, FourteenDailyBarsHoldTheirNumbers) {
  const int slot = kBodyWidth / bookStats::kMaxDailyDays;
  for (const char* text : {"999", "888", "30", "28"}) {
    const int width = textWidth(ubuntu_8_regular, text);
    std::printf("\"%s\" = %d px (slot %d)\n", text, width, slot);
    EXPECT_LT(width, slot) << text;
  }
}

TEST_F(BookStatsFitTest, SpanishHeadingsAndRowLabelsFit) {
  for (const char* heading : {tr(STR_RS_MINUTES_PER_DAY), tr(STR_RS_MINUTES_PER_WEEK)}) {
    EXPECT_LE(textWidth(ubuntu_12_bold, heading), kBodyWidth) << heading;
  }
  StatsCache::Book book{};
  book.firstDay = 9500;
  book.finishDay = 9600;
  book.seconds = 999 * 3600 + 59 * 60;
  book.sessions = 99999;
  finished::BookStatsRows rows;
  finished::buildBookStats(book, true, rows);
  for (uint8_t i = 0; i < rows.count; i++) {
    const auto& row = rows.rows[i];
    const int value = row.valueBelow ? 0 : textWidth(ubuntu_12_regular, row.value);
    EXPECT_LE(textWidth(ubuntu_12_regular, row.label) + 16 + value, kBodyWidth) << row.label;
  }
}

}  // namespace
