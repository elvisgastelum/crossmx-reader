#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "EpdFont.h"
#include "FakeState.h"
#include "builtinFonts/notosans_18_bold.h"
#include "builtinFonts/notosans_18_regular.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_8_regular.h"
#include "readingstats/ui/SleepStyleBand.h"

// What the band of the band sleep screens (cover or custom image) shows per
// clock, book and image case, through fillSleepBand() and the real strings.

namespace {

using readingstats::SleepBand;
using readingstats::SleepStats::FullPage;

constexpr int32_t kToday = 9847;                                       // 2026-12-17, a Thursday
constexpr uint32_t kLastDaysMinutes[7] = {25, 48, 55, 20, 18, 9, 42};  // Friday .. today

// Reading on the last seven days: a 7-day streak, 42 minutes today.
std::unique_ptr<StatsCache::Summary> sampleSummary() {
  auto s = std::make_unique<StatsCache::Summary>();
  s->sessions = 214;
  s->seconds = 48 * 3600 + 12 * 60;
  s->booksFinished = 7;
  s->firstDay = kToday - 6;
  s->lastDay = kToday;
  for (uint16_t i = 0; i < 7; i++) {
    s->days[i] = static_cast<uint16_t>(kToday - 6 + i);
    s->daySeconds[i] = kLastDaysMinutes[i] * 60;
  }
  s->dayCount = 7;
  s->readingDays = 7;
  s->run = 7;
  s->longestRun = 7;
  return s;
}

SleepBand fill(const StatsCache::Summary& summary, const bool hasClockChip, const int32_t today, const bool hasBook,
               const int progress) {
  auto scratch = std::make_unique<FullPage>();
  SleepBand band;
  readingstats::fillSleepBand(summary, hasClockChip, today, hasBook, progress, *scratch, band);
  return band;
}

std::vector<std::string> values(const SleepBand& band) {
  std::vector<std::string> out;
  for (uint8_t i = 0; i < band.cellCount; i++) out.emplace_back(band.cells[i].value);
  return out;
}

std::vector<std::string> labels(const SleepBand& band) {
  std::vector<std::string> out;
  for (uint8_t i = 0; i < band.cellCount; i++) out.emplace_back(band.cells[i].label);
  return out;
}

class SleepBandTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::resetAll();
    I18N.setLanguage(Language::EN);
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

TEST_F(SleepBandTest, WithAClockTheBandShowsDatedTodayStreakAndBookPercent) {
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, true, kToday, true, 64);
  EXPECT_EQ(nullptr, band.message);
  EXPECT_STREQ("Today \xc2\xb7 December 17, 2026", band.dateLine);
  EXPECT_EQ((std::vector<std::string>{"42m", "7", "64%"}), values(band));
  EXPECT_EQ((std::vector<std::string>{"today", "Current Streak", "of this book"}), labels(band));
}

TEST_F(SleepBandTest, WithoutAClockChipTodayAndStreakAreHidden) {
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, false, kToday, true, 64);
  EXPECT_EQ(nullptr, band.message);
  EXPECT_STREQ("", band.dateLine);
  EXPECT_EQ((std::vector<std::string>{"64%"}), values(band));
  EXPECT_EQ((std::vector<std::string>{"of this book"}), labels(band));
}

TEST_F(SleepBandTest, AClockWithoutADateHidesTodayAndStreak) {
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, true, StatsMath::NO_DAY, true, 64);
  EXPECT_STREQ("", band.dateLine);
  EXPECT_EQ((std::vector<std::string>{"64%"}), values(band));
}

TEST_F(SleepBandTest, UnknownProgressDropsTheBookPercent) {
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, true, kToday, true, -1);
  EXPECT_EQ((std::vector<std::string>{"42m", "7"}), values(band));
}

TEST_F(SleepBandTest, AFinishedBookShowsAHundredPercent) {
  const auto summary = sampleSummary();
  EXPECT_EQ((std::vector<std::string>{"100%"}), values(fill(*summary, false, kToday, true, 100)));
}

TEST_F(SleepBandTest, NoBookShowsNoBookInProgressAlone) {
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, true, kToday, false, 64);
  EXPECT_STREQ(tr(STR_RS_SLEEP_NO_BOOK), band.message);
  EXPECT_STREQ("", band.dateLine);
  EXPECT_EQ(0, band.cellCount);
}

TEST_F(SleepBandTest, NoCoverShowsNoCoverAlone) {
  const auto summary = sampleSummary();
  SleepBand band = fill(*summary, true, kToday, true, 64);
  readingstats::setSleepBandNoImage(band, readingstats::SleepBandImage::Cover);
  EXPECT_STREQ(tr(STR_RS_SLEEP_NO_COVER), band.message);
  EXPECT_STREQ("", band.dateLine);
  EXPECT_EQ(0, band.cellCount);
}

TEST_F(SleepBandTest, NoCustomImageShowsNoImageAlone) {
  const auto summary = sampleSummary();
  SleepBand band = fill(*summary, true, kToday, true, -1);
  readingstats::setSleepBandNoImage(band, readingstats::SleepBandImage::Custom);
  EXPECT_STREQ(tr(STR_RS_SLEEP_NO_IMAGE), band.message);
  EXPECT_STREQ("", band.dateLine);
  EXPECT_EQ(0, band.cellCount);
}

TEST_F(SleepBandTest, CustomImageWithoutABookShowsTodayAndStreak) {
  // Custom + band shows figures without an open book; it has no book percent.
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, true, kToday, true, -1);
  EXPECT_EQ(nullptr, band.message);
  EXPECT_EQ((std::vector<std::string>{"42m", "7"}), values(band));
}

TEST_F(SleepBandTest, NothingToShowShowsSleeping) {
  const auto summary = sampleSummary();
  const SleepBand band = fill(*summary, false, kToday, true, -1);
  EXPECT_STREQ(tr(STR_SLEEPING), band.message);
  EXPECT_EQ(0, band.cellCount);
}

int width(const EpdFont& font, const std::string& text) {
  int w = 0, h = 0;
  font.getTextDimensions(text.c_str(), &w, &h);
  return w;
}

// Lines of a greedy word wrap, as GfxRenderer::wrappedText breaks at spaces;
// a word wider than the line counts as too many lines.
int wrappedLines(const EpdFont& font, const std::string& text, const int lineWidth) {
  int lines = 1;
  std::string line;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = std::min(text.find(' ', start), text.size());
    const std::string word = text.substr(start, end - start);
    if (width(font, word) > lineWidth) return 99;
    const std::string joined = line.empty() ? word : line + " " + word;
    if (width(font, joined) <= lineWidth) {
      line = joined;
    } else {
      lines++;
      line = word;
    }
    start = end + 1;
  }
  return lines;
}

// Layout of SleepStyleBand.cpp on the narrowest portrait screen (480 x 800, X4
// and X4 Pro): margin 480 / 24 = 20, lines 440 px; three columns of 440 / 3 =
// 146 px with 6 px beside the text, so 134 px of text. The band is 800 - 800 *
// 188 / 1000 = 150 px high, 147 px under its rule. Fonts: SMALL is Ubuntu 8,
// UI_10 Ubuntu 10, UI_12 Ubuntu 12 (main.cpp), values Noto Sans 18 bold.
TEST_F(SleepBandTest, SpanishAndEnglishTextFitsTheBand) {
  constexpr int kLineWidth = 480 - 2 * 20;
  constexpr int kCellText = kLineWidth / 3 - 2 * 6;
  constexpr int kArea = 800 * 188 / 1000 - 3;
  const EpdFont small(&ubuntu_8_regular);
  const EpdFont ui10(&ubuntu_10_regular);
  const EpdFont boldSmaller(&ubuntu_12_bold);
  const EpdFont big(&notosans_18_bold);
  const int bigLine = notosans_18_regular.advanceY;
  const int ui10Line = ubuntu_10_regular.advanceY;
  const int smallLine = ubuntu_8_regular.advanceY;
  EXPECT_LE(ui10Line + 10 + bigLine + 4 + smallLine, kArea);
  EXPECT_LE(3 * ui10Line, kArea);

  // Widest figures: a full day today, a 3-digit streak.
  auto summary = sampleSummary();
  for (uint16_t i = 0; i < 7; i++) summary->daySeconds[i] = 23 * 3600 + 59 * 60;
  summary->run = 999;
  for (const Language language : {Language::ES, Language::EN}) {
    I18N.setLanguage(language);
    for (int32_t day = 9862; day < 9862 + 365; day++) {  // every day of 2027
      for (uint16_t i = 0; i < 7; i++) summary->days[i] = static_cast<uint16_t>(day - 6 + i);
      summary->lastDay = day;
      const SleepBand band = fill(*summary, true, day, true, 100);
      ASSERT_EQ(3, band.cellCount);
      EXPECT_LE(width(ui10, band.dateLine), kLineWidth) << band.dateLine;
      for (uint8_t i = 0; i < band.cellCount; i++) {
        // Too wide for Noto Sans 18 bold, a value falls back to UI_12 bold.
        EXPECT_LE(std::min(width(big, band.cells[i].value), width(boldSmaller, band.cells[i].value)), kCellText)
            << band.cells[i].value;
        EXPECT_LE(width(small, band.cells[i].label), kCellText) << band.cells[i].label;
      }
    }
    for (const char* message :
         {tr(STR_RS_SLEEP_NO_BOOK), tr(STR_RS_SLEEP_NO_COVER), tr(STR_RS_SLEEP_NO_IMAGE), tr(STR_SLEEPING)}) {
      EXPECT_LE(wrappedLines(ui10, message, kLineWidth), 3) << message;
    }
  }
}

}  // namespace
