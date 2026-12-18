#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "EpdFont.h"
#include "FinishedBooksRows.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"

// Spanish labels of the list summary and Book Stats rows checked to fit.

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

TEST_F(FinishedFitTest, SpanishListSummaryFits) {
  char out[kSummaryBytes];
  ASSERT_TRUE(formatSummary(out, sizeof(out), 256, 256, 2026));
  const int width = textWidth(ubuntu_10_regular, out);
  std::printf("summary \"%s\" = %d px (budget %d)\n", out, width, narrowestRowWidth());
  EXPECT_LE(width, narrowestRowWidth());
}

TEST_F(FinishedFitTest, SpanishListRowDetailFits) {
  StatsCache::Book b{};
  snprintf(b.title, sizeof(b.title), "Libro");
  b.firstDay = dayOf(2026, 1, 1);
  b.finishDay = dayOf(2026, 9, 30);
  b.seconds = 999 * 3600 + 59 * 60;
  ListRow row{};
  makeListRow(b, 0, true, row);
  const int budget = narrowestRowWidth();
  // The subtitle wraps to 2 lines; "septiembre" is the slack for word-wrap loss.
  const int width = textWidth(ubuntu_10_regular, row.detail);
  const int wrapBudget = 2 * budget - textWidth(ubuntu_10_regular, "septiembre");
  std::printf("detail \"%s\" = %d px (2 lines budget %d)\n", row.detail, width, wrapBudget);
  EXPECT_LT(strlen(row.detail), kDetailBytes - 1);
  EXPECT_LE(width, wrapBudget);
  // Each part between separators fits one line on its own.
  const std::string detail = row.detail;
  const std::string sep = "\xC2\xB7";
  size_t start = 0;
  while (start <= detail.size()) {
    size_t end = detail.find(sep, start);
    if (end == std::string::npos) end = detail.size();
    std::string part = detail.substr(start, end - start);
    while (!part.empty() && part.back() == ' ') part.pop_back();
    while (!part.empty() && part.front() == ' ') part.erase(0, 1);
    const int partW = textWidth(ubuntu_10_regular, part.c_str());
    std::printf("detail part \"%s\" = %d px (budget %d)\n", part.c_str(), partW, budget);
    EXPECT_LE(partW, budget) << part;
    start = end + sep.size();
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

    for (int tod = 0; tod < StatsMath::TIME_OF_DAY_COUNT; tod++) {
      memset(b.tod, 0, sizeof(b.tod));
      b.tod[tod] = 5000;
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
  }
  const int heading = textWidth(ubuntu_12_bold, tr(STR_RS_MINUTES_PER_WEEK));
  std::printf("heading \"%s\" = %d px (body %d)\n", tr(STR_RS_MINUTES_PER_WEEK), heading, kBodyWidth);
  EXPECT_LE(heading, kBodyWidth);
}

}  // namespace
