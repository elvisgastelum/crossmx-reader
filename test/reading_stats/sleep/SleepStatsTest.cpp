#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "EpdFont.h"
#include "FakeState.h"
#include "SleepStats.h"
#include "builtinFonts/notosans_18_bold.h"
#include "builtinFonts/ubuntu_10_bold.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"
#include "readingstats/ui/DateNote.h"

// The stored stats style, the Display > Sleep Screen option mapping, and which
// figures the Full sleep page shows per clock and book case, through
// fillFullPage() and the real strings.

namespace {

namespace SleepStats = readingstats::SleepStats;
using SleepStats::FullPage;
using SleepStats::Style;

constexpr int32_t kToday = 9847;                                       // 2026-12-17, a Thursday
constexpr uint32_t kLastDaysMinutes[7] = {25, 48, 55, 20, 18, 9, 42};  // Friday .. today

// Reading on the last seven days, 7 books finished.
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

FullPage fill(const StatsCache::Summary& summary, const bool datesKnown, const int32_t today, const char* title,
              const int progress, const char* note = nullptr) {
  auto page = std::make_unique<FullPage>();
  SleepStats::fillFullPage(summary, datesKnown, today, title, progress, *page, note);
  return *page;
}

std::vector<std::string> boxLabels(const FullPage& page) {
  std::vector<std::string> out;
  for (uint8_t i = 0; i < page.boxCount; i++) out.emplace_back(page.boxes[i].label);
  return out;
}

class SleepStatsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::resetAll();
    I18N.setLanguage(Language::EN);
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

std::string fileBytes() { return fake::contents(SleepStats::PATH); }

TEST_F(SleepStatsTest, MissingFileReadsAsOff) { EXPECT_EQ(Style::Off, SleepStats::load()); }

TEST_F(SleepStatsTest, SavedChoiceIsReadBackAndStoredWithItsVersion) {
  for (const Style style : {Style::Full, Style::CoverBand, Style::CustomBand, Style::Off}) {
    ASSERT_TRUE(SleepStats::save(style));
    EXPECT_EQ(std::string({static_cast<char>(SleepStats::VERSION), static_cast<char>(style)}), fileBytes());
    EXPECT_EQ(style, SleepStats::load());
  }
}

TEST_F(SleepStatsTest, ShortFileOtherVersionOrUnknownStyleReadsAsOff) {
  fake::add(SleepStats::PATH, std::string({static_cast<char>(SleepStats::VERSION)}));
  EXPECT_EQ(Style::Off, SleepStats::load());
  fake::add(SleepStats::PATH, std::string({static_cast<char>(SleepStats::VERSION + 1), 1}));
  EXPECT_EQ(Style::Off, SleepStats::load());
  fake::add(SleepStats::PATH, std::string({static_cast<char>(SleepStats::VERSION), 4}));
  EXPECT_EQ(Style::Off, SleepStats::load());
  const uint8_t valid[] = {SleepStats::VERSION, 1};
  EXPECT_EQ(Style::Full, SleepStats::decode(valid, sizeof(valid)));
  EXPECT_EQ(Style::Off, SleepStats::decode(nullptr, 0));
}

TEST_F(SleepStatsTest, StylesKeepTheirStoredNumbers) {
  EXPECT_EQ(0, static_cast<int>(Style::Off));
  EXPECT_EQ(1, static_cast<int>(Style::Full));
  EXPECT_EQ(2, static_cast<int>(Style::CoverBand));
  EXPECT_EQ(3, static_cast<int>(Style::CustomBand));
  EXPECT_EQ(4, SleepStats::STYLE_COUNT);
}

TEST_F(SleepStatsTest, StyleNamesAreTheSleepScreenChoices) {
  EXPECT_STREQ("", SleepStats::styleName(Style::Off));
  EXPECT_STREQ("Statistics", SleepStats::styleName(Style::Full));
  EXPECT_STREQ("Custom + Statistics", SleepStats::styleName(Style::CustomBand));
  EXPECT_STREQ("Cover + Statistics", SleepStats::styleName(Style::CoverBand));
}

// Display > Sleep Screen: upstream sleepScreen 0..8, then the stats options.
constexpr uint8_t kDark = 0, kLight = 1, kCustom = 2, kCover = 3, kBlank = 5, kQuickResume = 6, kCoverTransparent = 8;

TEST_F(SleepStatsTest, StatsOptionsFollowTheNineUpstreamModes) {
  EXPECT_EQ(9, SleepStats::kStatsOption);
  EXPECT_EQ(10, SleepStats::kCustomStatsOption);
  EXPECT_EQ(11, SleepStats::kCoverStatsOption);
  EXPECT_EQ(12, SleepStats::kOptionCount);
}

TEST_F(SleepStatsTest, StoredPairShowsItsOption) {
  for (uint8_t mode = 0; mode < SleepStats::kUpstreamModeCount; mode++) {
    EXPECT_EQ(mode, SleepStats::optionFor(mode, Style::Off)) << int(mode);
  }
  EXPECT_EQ(SleepStats::kStatsOption, SleepStats::optionFor(kLight, Style::Full));
  EXPECT_EQ(SleepStats::kCustomStatsOption, SleepStats::optionFor(kCustom, Style::CustomBand));
  EXPECT_EQ(SleepStats::kCoverStatsOption, SleepStats::optionFor(kCover, Style::CoverBand));
  // A CoverBand stored by the old stats menu with another mode is still Cover + Statistics.
  EXPECT_EQ(SleepStats::kCoverStatsOption, SleepStats::optionFor(kBlank, Style::CoverBand));
}

TEST_F(SleepStatsTest, ModesThatSkipTheStatsHookShowThemselves) {
  // Quick Resume and the transparent modes return before the stats hook.
  for (uint8_t mode = kQuickResume; mode <= kCoverTransparent; mode++) {
    for (const Style style : {Style::Full, Style::CoverBand, Style::CustomBand}) {
      EXPECT_EQ(mode, SleepStats::optionFor(mode, style)) << int(mode);
    }
  }
}

TEST_F(SleepStatsTest, OutOfRangeSleepScreenShowsTheFirstOption) {
  EXPECT_EQ(0, SleepStats::optionFor(SleepStats::kUpstreamModeCount, Style::Off));
  EXPECT_EQ(0, SleepStats::optionFor(255, Style::Full));
}

TEST_F(SleepStatsTest, UpstreamOptionStoresItsModeAndClearsTheStyle) {
  for (uint8_t mode = 0; mode < SleepStats::kUpstreamModeCount; mode++) {
    const auto choice = SleepStats::choiceFor(mode, kCover, Style::CoverBand);
    EXPECT_EQ(mode, choice.sleepScreen);
    EXPECT_EQ(Style::Off, choice.style);
  }
}

TEST_F(SleepStatsTest, StatisticsKeepsAModeThatShowsIt) {
  const auto choice = SleepStats::choiceFor(SleepStats::kStatsOption, kLight, Style::Off);
  EXPECT_EQ(kLight, choice.sleepScreen);
  EXPECT_EQ(Style::Full, choice.style);
}

TEST_F(SleepStatsTest, StatisticsReplacesAModeThatHidesItWithDark) {
  for (uint8_t mode = kQuickResume; mode <= kCoverTransparent; mode++) {
    const auto choice = SleepStats::choiceFor(SleepStats::kStatsOption, mode, Style::Off);
    EXPECT_EQ(kDark, choice.sleepScreen) << int(mode);
    EXPECT_EQ(Style::Full, choice.style);
  }
}

TEST_F(SleepStatsTest, MixedOptionsSetTheUpstreamImageMode) {
  const auto custom = SleepStats::choiceFor(SleepStats::kCustomStatsOption, kQuickResume, Style::Off);
  EXPECT_EQ(kCustom, custom.sleepScreen);
  EXPECT_EQ(Style::CustomBand, custom.style);
  const auto cover = SleepStats::choiceFor(SleepStats::kCoverStatsOption, kDark, Style::Full);
  EXPECT_EQ(kCover, cover.sleepScreen);
  EXPECT_EQ(Style::CoverBand, cover.style);
}

TEST_F(SleepStatsTest, EveryOptionRoundTrips) {
  for (uint8_t option = 0; option < SleepStats::kOptionCount; option++) {
    const auto choice = SleepStats::choiceFor(option, kDark, Style::Off);
    EXPECT_EQ(option, SleepStats::optionFor(choice.sleepScreen, choice.style)) << int(option);
  }
}

TEST_F(SleepStatsTest, OutOfRangeOptionKeepsBoth) {
  const auto choice = SleepStats::choiceFor(SleepStats::kOptionCount, kBlank, Style::CustomBand);
  EXPECT_EQ(kBlank, choice.sleepScreen);
  EXPECT_EQ(Style::CustomBand, choice.style);
}

// RST-49: "Set as sleep screen" keeps the stats band with the picked image.
TEST_F(SleepStatsTest, StatisticsBecomesCustomStatisticsOnASleepImage) {
  for (uint8_t mode = 0; mode < SleepStats::kFirstModeWithoutStats; mode++) {
    const Style result = SleepStats::styleForSleepImage(mode, Style::Full);
    EXPECT_EQ(Style::CustomBand, result) << int(mode);
    EXPECT_EQ(SleepStats::kCustomStatsOption, SleepStats::optionFor(kCustom, result)) << int(mode);
  }
}

TEST_F(SleepStatsTest, CoverStatisticsBecomesCustomStatisticsOnASleepImage) {
  for (uint8_t mode = 0; mode < SleepStats::kFirstModeWithoutStats; mode++) {
    EXPECT_EQ(Style::CustomBand, SleepStats::styleForSleepImage(mode, Style::CoverBand)) << int(mode);
  }
}

TEST_F(SleepStatsTest, CustomStatisticsStaysOnASleepImage) {
  EXPECT_EQ(Style::CustomBand, SleepStats::styleForSleepImage(kCustom, Style::CustomBand));
}

TEST_F(SleepStatsTest, UpstreamModesKeepTheirOffStyle) {
  for (uint8_t mode = 0; mode < SleepStats::kUpstreamModeCount; mode++) {
    const Style result = SleepStats::styleForSleepImage(mode, Style::Off);
    EXPECT_EQ(Style::Off, result) << int(mode);
    EXPECT_EQ(kCustom, SleepStats::optionFor(kCustom, result)) << int(mode);
  }
}

// Quick Resume, or a JPEG picked in a transparent mode: the image shows as plain
// Custom, even with a style left behind by the web settings page.
TEST_F(SleepStatsTest, ModesThatSkipTheStatsHookClearAStyleLeftBehind) {
  for (uint8_t mode = kQuickResume; mode <= kCoverTransparent; mode++) {
    for (const Style style : {Style::Full, Style::CoverBand, Style::CustomBand}) {
      const Style result = SleepStats::styleForSleepImage(mode, style);
      EXPECT_EQ(Style::Off, result) << int(mode);
      EXPECT_EQ(kCustom, SleepStats::optionFor(kCustom, result)) << int(mode);
    }
  }
}

TEST_F(SleepStatsTest, OutOfRangeSleepScreenGivesPlainCustom) {
  for (const uint8_t sleepScreen : {SleepStats::kUpstreamModeCount, uint8_t(255)}) {
    for (const Style style : {Style::Off, Style::Full, Style::CoverBand, Style::CustomBand}) {
      EXPECT_EQ(Style::Off, SleepStats::styleForSleepImage(sleepScreen, style)) << int(sleepScreen);
    }
  }
}

TEST_F(SleepStatsTest, WithAClockTheDatedFiguresAndTheBookAppear) {
  const auto summary = sampleSummary();
  const FullPage page = fill(*summary, true, kToday, "The Quiet Harbor", 64);
  EXPECT_TRUE(page.dated);
  EXPECT_STREQ("Today \xc2\xb7 December 17, 2026", page.todayLabel);
  EXPECT_STREQ("42m", page.todayValue);
  EXPECT_STREQ("of reading \xc2\xb7 7-day streak", page.streakLine);
  EXPECT_EQ((std::vector<std::string>{"7-day avg", "this week", "Books Finished"}), boxLabels(page));
  EXPECT_STREQ("31m", page.boxes[0].value);     // 217 min / 7
  EXPECT_STREQ("1h 29m", page.boxes[1].value);  // Monday .. today: 20 + 18 + 9 + 42 min
  EXPECT_STREQ("7", page.boxes[2].value);
  EXPECT_TRUE(page.hasBook);
  EXPECT_STREQ("The Quiet Harbor", page.title);
  EXPECT_EQ(64, page.progress);
  EXPECT_STREQ("64%", page.progressText);
}

TEST_F(SleepStatsTest, WithoutAClockChipOnlyTheFinishedCountAndBookAppear) {
  const auto summary = sampleSummary();
  const FullPage page = fill(*summary, false, kToday, "The Quiet Harbor", 64);
  EXPECT_FALSE(page.dated);
  EXPECT_STREQ("", page.todayLabel);
  EXPECT_STREQ("", page.todayValue);
  EXPECT_STREQ("", page.streakLine);
  EXPECT_EQ((std::vector<std::string>{"Books Finished"}), boxLabels(page));
  EXPECT_STREQ("7", page.boxes[0].value);
  EXPECT_TRUE(page.hasBook);
}

// The Full page by time state: trusted and estimated show the same dated figures (an estimate adds its note),
// never synced hides them with the never-synced note, and the finished count and book stay.
TEST_F(SleepStatsTest, FullPageFollowsTheTimeState) {
  using timeState::State;
  const auto summary = sampleSummary();
  for (const State state : {State::Trusted, State::Drifting, State::Estimated, State::NeverSynced}) {
    const bool known = readingstats::datesKnown(state);
    const FullPage page = fill(*summary, known, known ? kToday : StatsMath::NO_DAY, "The Quiet Harbor", 64,
                               readingstats::dateNote(state));
    EXPECT_EQ(known, page.dated) << static_cast<int>(state);
    EXPECT_EQ(known ? 3 : 1, page.boxCount) << static_cast<int>(state);
    EXPECT_STREQ(known ? "42m" : "", page.todayValue) << static_cast<int>(state);
    EXPECT_TRUE(page.hasBook);
    switch (state) {
      case State::Trusted:
        EXPECT_EQ(nullptr, page.note);
        break;
      case State::Drifting:
      case State::Estimated:
        EXPECT_STREQ("Estimated until Wi-Fi sync", page.note);
        break;
      case State::NeverSynced:
        EXPECT_STREQ(tr(STR_RS_NEVER_SYNCED_NOTE), page.note);
        break;
    }
  }
}

TEST_F(SleepStatsTest, NoteIsEmptyUnlessGiven) {
  const auto summary = sampleSummary();
  EXPECT_EQ(nullptr, fill(*summary, true, kToday, "Book", 10).note);
}

TEST_F(SleepStatsTest, AClockWithoutADateHidesTheDatedFigures) {
  const auto summary = sampleSummary();
  const FullPage page = fill(*summary, true, StatsMath::NO_DAY, "The Quiet Harbor", 64);
  EXPECT_FALSE(page.dated);
  EXPECT_EQ((std::vector<std::string>{"Books Finished"}), boxLabels(page));
}

TEST_F(SleepStatsTest, NoBookOrAFinishedBookShowsNoBookInProgress) {
  const auto summary = sampleSummary();
  EXPECT_FALSE(fill(*summary, true, kToday, nullptr, -1).hasBook);
  EXPECT_FALSE(fill(*summary, true, kToday, "", 10).hasBook);
  EXPECT_FALSE(fill(*summary, false, kToday, "Done Book", 100).hasBook);
  // The dated figures stay when there is no book.
  EXPECT_TRUE(fill(*summary, true, kToday, nullptr, -1).dated);
}

TEST_F(SleepStatsTest, UnknownProgressKeepsTheBookWithoutAPercent) {
  const auto summary = sampleSummary();
  const FullPage page = fill(*summary, true, kToday, "The Quiet Harbor", -1);
  EXPECT_TRUE(page.hasBook);
  EXPECT_EQ(-1, page.progress);
  EXPECT_STREQ("", page.progressText);
}

TEST_F(SleepStatsTest, FullPageLeavesTheAuthorEmptyAndStillHidesAFinishedBook) {
  const auto summary = sampleSummary();
  const FullPage page = fill(*summary, true, kToday, "The Quiet Harbor", 64);
  EXPECT_STREQ("", page.author);
  EXPECT_FALSE(fill(*summary, true, kToday, "The Quiet Harbor", 100).hasBook);
  EXPECT_FALSE(fill(*summary, true, kToday, "The Quiet Harbor", 98).hasBook);
  EXPECT_TRUE(fill(*summary, true, kToday, "The Quiet Harbor", 97).hasBook);
}

FullPage splash(const StatsCache::Summary& summary, const bool datesKnown, const int32_t today,
                const SleepStats::SplashBook* book, const char* note = nullptr) {
  auto page = std::make_unique<FullPage>();
  SleepStats::fillSplashPage(summary, datesKnown, today, book, *page, note);
  return *page;
}

TEST_F(SleepStatsTest, SplashPageShowsTheFiguresAndTheBookWithItsAuthor) {
  const auto summary = sampleSummary();
  const SleepStats::SplashBook book{"The Quiet Harbor", "Ana Soler", 64};
  const FullPage page = splash(*summary, true, kToday, &book);
  EXPECT_TRUE(page.dated);
  EXPECT_STREQ("42m", page.todayValue);
  EXPECT_EQ((std::vector<std::string>{"7-day avg", "this week", "Books Finished"}), boxLabels(page));
  EXPECT_TRUE(page.hasBook);
  EXPECT_STREQ("The Quiet Harbor", page.title);
  EXPECT_STREQ("Ana Soler", page.author);
  EXPECT_EQ(64, page.progress);
  EXPECT_STREQ("64%", page.progressText);
}

TEST_F(SleepStatsTest, SplashPageShowsAFinishedBookAt100Percent) {
  const auto summary = sampleSummary();
  const SleepStats::SplashBook book{"Done Book", "Ana Soler", 100};
  const FullPage page = splash(*summary, true, kToday, &book);
  EXPECT_TRUE(page.hasBook);
  EXPECT_EQ(100, page.progress);
  EXPECT_STREQ("100%", page.progressText);
}

TEST_F(SleepStatsTest, SplashPageKeepsTheBookWithUnknownProgressOrNoAuthor) {
  const auto summary = sampleSummary();
  const SleepStats::SplashBook book{"The Quiet Harbor", nullptr, -1};
  const FullPage page = splash(*summary, true, kToday, &book);
  EXPECT_TRUE(page.hasBook);
  EXPECT_EQ(-1, page.progress);
  EXPECT_STREQ("", page.progressText);
  EXPECT_STREQ("", page.author);
}

TEST_F(SleepStatsTest, SplashPageWithoutABookKeepsTheFigures) {
  const auto summary = sampleSummary();
  const FullPage page = splash(*summary, true, kToday, nullptr);
  EXPECT_FALSE(page.hasBook);
  EXPECT_STREQ("", page.title);
  EXPECT_STREQ("", page.author);
  EXPECT_TRUE(page.dated);
  EXPECT_EQ(3, page.boxCount);
  EXPECT_STREQ("42m", page.todayValue);
  EXPECT_STREQ("of reading \xc2\xb7 7-day streak", page.streakLine);
  EXPECT_STREQ("1h 29m", page.boxes[1].value);
}

TEST_F(SleepStatsTest, SplashPageKeepsTheEstimatedNoteAndTheDatedFigures) {
  using timeState::State;
  const auto summary = sampleSummary();
  const SleepStats::SplashBook book{"The Quiet Harbor", "Ana Soler", 64};
  const FullPage page = splash(*summary, true, kToday, &book, readingstats::dateNote(State::Estimated));
  EXPECT_STREQ("Estimated until Wi-Fi sync", page.note);
  EXPECT_TRUE(page.dated);
  EXPECT_STREQ("42m", page.todayValue);
  EXPECT_STREQ("of reading \xc2\xb7 7-day streak", page.streakLine);
  EXPECT_STREQ("1h 29m", page.boxes[1].value);
}

TEST_F(SleepStatsTest, SplashPageNeverSyncedShowsOnlyTheFinishedBox) {
  using timeState::State;
  const auto summary = sampleSummary();
  const SleepStats::SplashBook book{"The Quiet Harbor", "Ana Soler", 64};
  const FullPage page = splash(*summary, false, StatsMath::NO_DAY, &book, readingstats::dateNote(State::NeverSynced));
  EXPECT_FALSE(page.dated);
  EXPECT_EQ((std::vector<std::string>{"Books Finished"}), boxLabels(page));
  EXPECT_TRUE(page.hasBook);
}

TEST_F(SleepStatsTest, SplashPageCutsLongTextAtACharacterBoundary) {
  const auto summary = sampleSummary();
  // Two-byte characters, so an odd byte limit would fall inside one.
  std::string author;
  while (author.size() < 2 * FullPage::kAuthorBytes) author += "\xc3\xa9";
  std::string title;
  while (title.size() < 200) title += "\xc3\xa9";
  const SleepStats::SplashBook book{title.c_str(), author.c_str(), 5};
  const FullPage page = splash(*summary, true, kToday, &book);
  const size_t authorLength = std::strlen(page.author);
  EXPECT_EQ(0u, authorLength % 2);
  EXPECT_EQ(FullPage::kAuthorBytes - 2, authorLength);
  EXPECT_EQ(author.substr(0, authorLength), page.author);
  const size_t titleLength = std::strlen(page.title);
  EXPECT_EQ(0u, titleLength % 2);
  EXPECT_GT(titleLength, 0u);
  EXPECT_EQ(title.substr(0, titleLength), page.title);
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

// Layout of SleepStyleFull.cpp on the narrowest portrait screen (480 px, X4 and
// X4 Pro): margin 480 / 24 = 20, lines 440 px; three boxes of (440 - 2 * 8) / 3
// = 141 px with 6 px beside the text, so 129 px of text. Fonts: UI_12 is Ubuntu 12, SMALL
// is Ubuntu 8 (main.cpp), the big figure Noto Sans 18 bold.
TEST_F(SleepStatsTest, SpanishAndEnglishTextFitsTheSleepPage) {
  constexpr int kLineWidth = 480 - 2 * 20;
  constexpr int kBoxText = (kLineWidth - 2 * 8) / 3 - 2 * 6;
  const EpdFont regular(&ubuntu_12_regular);
  const EpdFont bold(&ubuntu_12_bold);
  const EpdFont small(&ubuntu_8_regular);
  const EpdFont big(&notosans_18_bold);
  const EpdFont boldSmaller(&ubuntu_10_bold);

  // Widest figures: a full day today, a 3-digit streak, a full week, 4-digit count.
  auto summary = sampleSummary();
  for (uint16_t i = 0; i < 7; i++) summary->daySeconds[i] = 23 * 3600 + 59 * 60;
  summary->run = 999;
  summary->booksFinished = 9999;
  int widest = 0;
  for (const Language language : {Language::ES, Language::EN}) {
    I18N.setLanguage(language);
    for (int32_t day = 9862; day < 9862 + 365; day++) {  // every day of 2027
      for (uint16_t i = 0; i < 7; i++) summary->days[i] = static_cast<uint16_t>(day - 6 + i);
      summary->lastDay = day;
      const FullPage page = fill(*summary, true, day, "Book", 64);
      ASSERT_TRUE(page.dated);
      EXPECT_LE(width(regular, page.todayLabel), kLineWidth) << page.todayLabel;
      EXPECT_LE(width(big, page.todayValue), kLineWidth) << page.todayValue;
      EXPECT_LE(width(regular, page.streakLine), kLineWidth) << page.streakLine;
      for (uint8_t i = 0; i < page.boxCount; i++) {
        // Too wide for UI_12 bold, a value falls back to UI_10 bold.
        EXPECT_LE(width(boldSmaller, page.boxes[i].value), kBoxText) << page.boxes[i].value;
        EXPECT_LE(wrappedLines(small, page.boxes[i].label, kBoxText), 2) << page.boxes[i].label;
        widest = std::max(widest, width(bold, page.boxes[i].value));
      }
    }
    EXPECT_LE(width(small, tr(STR_RS_CURRENTLY_READING)), kLineWidth);
    EXPECT_LE(width(small, tr(STR_SLEEPING)), kLineWidth);
    // STR_RS_SLEEP_NO_BOOK wraps in UI_10 (Ubuntu 10) to at most 3 lines.
    EXPECT_LE(wrappedLines(EpdFont(&ubuntu_10_regular), tr(STR_RS_SLEEP_NO_BOOK), kLineWidth), 3);
  }
  std::printf("widest box value in UI_12 bold = %d px (box text %d)\n", widest, kBoxText);
}

// The Sleep Screen popup lists the choices in UI_12 inside 480 - 2 * 20 - 2 * 16 px.
TEST_F(SleepStatsTest, SpanishAndEnglishSleepScreenChoicesFit) {
  constexpr int kPopupText = 480 - 2 * 20 - 2 * 16;
  const EpdFont regular(&ubuntu_12_regular);
  for (const Language language : {Language::ES, Language::EN}) {
    I18N.setLanguage(language);
    for (const Style style : {Style::Full, Style::CoverBand, Style::CustomBand}) {
      EXPECT_LE(width(regular, SleepStats::styleName(style)), kPopupText) << SleepStats::styleName(style);
    }
  }
}

}  // namespace

// Sync On Sleep dated sessions after the sleep screen was drawn: the stats page is drawn again only then.
TEST(SleepStatsRedraw, DatedSessionsRedrawEveryStatsStyle) {
  for (const Style style : {Style::Full, Style::CoverBand, Style::CustomBand}) {
    EXPECT_TRUE(SleepStats::redrawAfterDating(3, false, SleepStats::kUpstreamDark, style));
  }
}

TEST(SleepStatsRedraw, NothingDatedIsNeverRedrawn) {
  EXPECT_FALSE(SleepStats::redrawAfterDating(0, false, SleepStats::kUpstreamDark, Style::Full));
}

TEST(SleepStatsRedraw, SleepWithoutAStatsPageIsNeverRedrawn) {
  EXPECT_FALSE(SleepStats::redrawAfterDating(3, false, SleepStats::kUpstreamCover, Style::Off));
}

TEST(SleepStatsRedraw, QuickResumeIsNeverRedrawn) {
  // Quick Resume chosen as the mode, or after a timeout, keeps its frame and shows no stats.
  EXPECT_FALSE(SleepStats::redrawAfterDating(3, true, SleepStats::kUpstreamDark, Style::Full));
  for (uint8_t mode = SleepStats::kFirstModeWithoutStats; mode < SleepStats::kUpstreamModeCount; ++mode) {
    EXPECT_FALSE(SleepStats::redrawAfterDating(3, false, mode, Style::Full)) << int(mode);
  }
}
