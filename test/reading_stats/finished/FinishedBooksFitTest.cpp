#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "EpdFont.h"
#include "FinishedBooksRows.h"
#include "builtinFonts/ubuntu_10_bold.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"

// The texts of the Finished Books list (480x800 and 800x480) and the Spanish Book Stats rows fit.

namespace {

using namespace readingstats;
using namespace readingstats::finished;

struct ThemeRow {
  int listInset;
  int listSidePadding;
  int listScrollWidth;
};

// Narrowest portrait width: X4 and X4 Pro are 800x480, X3 is 792x528 (BoardConfig.h).
constexpr int kNarrowestPortraitWidth = 480;
// List metrics per theme: BaseTheme.h:173-176, LyraTheme.h:24-27, RoundedRaffTheme.h:23-26.
constexpr ThemeRow kThemes[] = {{0, 20, 4}, {20, 8, 4}, {20, 20, 4}};
// contentSidePadding is 20 in all themes.
constexpr int kBodyWidth = kNarrowestPortraitWidth - 2 * 20;
constexpr int kRowGap = 16;

int narrowestRowWidth() {
  int narrowest = kNarrowestPortraitWidth;
  for (const ThemeRow& t : kThemes) {
    narrowest =
        std::min(narrowest, kNarrowestPortraitWidth - 2 * t.listInset - 2 * t.listSidePadding - t.listScrollWidth);
  }
  return narrowest;
}

int textWidth(const EpdFontData& data, const char* text) {
  const EpdFont font(&data);
  int w = 0, h = 0;
  font.getTextDimensions(text, &w, &h);
  return w;
}

int32_t dayOf(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468 - 10957;
}

class FinishedFitTest : public ::testing::Test {
 protected:
  void SetUp() override { I18N.setLanguage(Language::ES); }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

// Portrait and landscape of the 800x480 panels: the screen width less the button hints, which take
// 40 px of the width in landscape (UITheme::getScreenSafeArea).
constexpr int kListWidths[] = {480, 800 - 40};

int rowWidth(const int screenWidth) { return narrowestRowWidth() + screenWidth - kNarrowestPortraitWidth; }

// The header holds the title and, right of it, the year's count. A centered title loses the count's
// width on both sides (header.h); a left one starts right of the back button on touch boards.
// BaseTheme::drawHeader draws the count in SMALL_FONT_ID.
TEST_F(FinishedFitTest, HeaderTitleAndCountFit) {
  constexpr int kHeaderPadding = 18;
  constexpr int kLabelGap = 6;
  constexpr int kBackButton = 56;
  constexpr unsigned kMostBooks = 256 + 32;  // MAX_FINISHED_BOOKS here and MAX_ACTIVITY_BOOKS of the server
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    char out[kSummaryBytes];
    ASSERT_TRUE(formatSummary(out, sizeof(out), kMostBooks, kMostBooks, 2026));
    const char* count = splitSummary(out);
    ASSERT_NE(nullptr, count);
    const int title = textWidth(ubuntu_12_bold, tr(STR_RS_FINISHED_BOOKS));
    const int label = textWidth(ubuntu_8_regular, count) + kLabelGap;
    for (const int width : kListWidths) {
      const int content = width - 2 * kHeaderPadding;
      std::printf("header \"%s\" = %d px, \"%s\" = %d px (content %d)\n", tr(STR_RS_FINISHED_BOOKS), title, count,
                  label, content);
      EXPECT_LE(title + 2 * label, content);
      EXPECT_LE(title + label, content - kBackButton);
    }
  }
}

TEST_F(FinishedFitTest, MonthHeadingsFit) {
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    for (unsigned month = 1; month <= 12; month++) {
      char out[kHeadingBytes];
      ASSERT_TRUE(formatMonthHeading(out, sizeof(out), dayOf(2026, month, 28), kMaxRows));
      for (const int width : kListWidths) EXPECT_LE(textWidth(ubuntu_10_bold, out), rowWidth(width)) << out;
    }
  }
}

// The detail is one line, also with the longest values.
TEST_F(FinishedFitTest, ListRowDetailFitsOneLine) {
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    for (unsigned month = 1; month <= 12; month++) {
      StatsCache::Book b{};
      b.firstDay = 0;
      b.finishDay = dayOf(2099, month, 28);
      b.seconds = UINT32_MAX;
      ListRow row{};
      makeListRow(b, 0, true, row);
      const std::string detail = row.detail;
      ASSERT_LT(detail.size(), kDetailBytes - 1);
      const std::string duration = language == Language::EN ? "1193046h 28m" : "1193046 h 28 min";
      ASSERT_GT(detail.size(), duration.size());
      EXPECT_EQ(duration, detail.substr(detail.size() - duration.size()));  // not cut
      for (const int width : kListWidths)
        EXPECT_LE(textWidth(ubuntu_10_regular, row.detail), rowWidth(width)) << detail;
    }
  }
}

TEST_F(FinishedFitTest, SpanishBookStatsRowsFit) {
  for (const uint32_t sessions : {99999u, 2u}) {
    StatsCache::Book b{};
    snprintf(b.title, sizeof(b.title), "Libro");
    b.firstDay = dayOf(2026, 1, 1);
    b.finishDay = dayOf(2026, 9, 30);
    b.seconds = 999 * 3600 + 59 * 60;
    b.sessions = sessions;
    b.pages = 99999;
    b.pagedSeconds = b.seconds;
    b.newestWeek = dayOf(2026, 9, 28);
    for (size_t i = 0; i < StatsCache::BOOK_WEEKS; i++) b.weekSeconds[i] = 3600;

    BookStatsRows r;
    buildBookStats(b, true, r);
    for (size_t i = 0; i < r.count; i++) {
      const int labelW = textWidth(ubuntu_12_regular, r.rows[i].label);
      if (r.rows[i].valueBelow) {
        // Drawn as addRow(label, "") then addNote(value); notes use UI_10.
        const int valueW = textWidth(ubuntu_10_regular, r.rows[i].value);
        std::printf("[%u sessions] below \"%s\" = %d px, note \"%s\" = %d px (body %d)\n",
                    static_cast<unsigned>(sessions), r.rows[i].label, labelW, r.rows[i].value, valueW, kBodyWidth);
        EXPECT_LE(labelW, kBodyWidth - kRowGap) << r.rows[i].label;
        EXPECT_LE(valueW, kBodyWidth) << r.rows[i].label;
      } else {
        const int valueW = textWidth(ubuntu_12_regular, r.rows[i].value);
        std::printf("[%u sessions] row \"%s\" = %d px, value \"%s\" = %d px (body %d)\n",
                    static_cast<unsigned>(sessions), r.rows[i].label, labelW, r.rows[i].value, valueW, kBodyWidth);
        EXPECT_LE(valueW, kBodyWidth / 2) << r.rows[i].label;
        EXPECT_LE(labelW + kRowGap + valueW, kBodyWidth) << r.rows[i].label;
      }
    }
  }
  const int heading = textWidth(ubuntu_12_bold, tr(STR_RS_MINUTES_PER_WEEK));
  std::printf("heading \"%s\" = %d px (body %d)\n", tr(STR_RS_MINUTES_PER_WEEK), heading, kBodyWidth);
  EXPECT_LE(heading, kBodyWidth);
}

}  // namespace
