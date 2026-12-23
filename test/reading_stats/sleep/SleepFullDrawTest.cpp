#include "SleepDrawFixture.h"
#include "readingstats/ui/SleepStyleFull.h"

// What drawSleepStyleFull() draws, through a renderer that records every text.

using namespace sleepdraw;

namespace {

using SleepFullDrawTest = SleepDrawTest;

bool draw(GfxRenderer& renderer) {
  return readingstats::drawSleepStyleFull(renderer, [] {});
}

TEST_F(SleepFullDrawTest, TheFiguresAddTheOtherReaders) {
  for (const bool other : {false, true}) {
    otherReader = other;
    GfxRenderer renderer(480, 800);
    ASSERT_TRUE(draw(renderer));
    EXPECT_TRUE(drew(renderer, other ? "1h 12m" : "42m"));  // today
  }
}

TEST_F(SleepFullDrawTest, TheFinishedBoxCountsTheBooksOfEveryReader) {
  const auto drewValue = [](const GfxRenderer& renderer, const std::string& value) {
    return std::any_of(renderer.texts.begin(), renderer.texts.end(),
                       [&](const GfxRenderer::Text& t) { return t.text == value; });
  };
  for (const bool dated : {true, false}) {
    if (!dated) today = {StatsMath::NO_DAY, timeState::State::NeverSynced};
    finished = {true, 47, 0};
    GfxRenderer account(480, 800);
    ASSERT_TRUE(draw(account));
    EXPECT_TRUE(drewValue(account, "47"));

    finished = {};  // the book cache could not be read: this reader's own count
    GfxRenderer own(480, 800);
    ASSERT_TRUE(draw(own));
    EXPECT_TRUE(drewValue(own, "1"));
  }
}

TEST_F(SleepFullDrawTest, ACountWithoutTheOtherReadersHasANoteBelowTheDateNote) {
  for (const auto [width, height] : kScreens) {
    for (const Language language : kLanguages) {
      I18N.setLanguage(language);
      for (const bool leftOut : {false, true}) {
        finished = {.known = true, .total = 1, .othersLeftOut = leftOut};
        GfxRenderer renderer(width, height);
        ASSERT_TRUE(draw(renderer));
        EXPECT_TRUE(drew(renderer, tr(STR_RS_ESTIMATED_NOTE)));
        EXPECT_EQ(leftOut, drew(renderer, tr(STR_RS_CUT_READERS)));
        expectNoClippedLine(renderer);
      }
    }
  }
}

TEST_F(SleepFullDrawTest, NoLineIsClippedOnEitherScreenShape) {
  for (const auto [width, height] : kScreens) {
    for (const Language language : kLanguages) {
      I18N.setLanguage(language);
      GfxRenderer renderer(width, height);
      ASSERT_TRUE(draw(renderer));
      EXPECT_TRUE(drew(renderer, tr(STR_RS_ESTIMATED_NOTE)));
      EXPECT_TRUE(drew(renderer, "Dune"));
      EXPECT_TRUE(drew(renderer, tr(STR_SLEEPING)));
      expectNoClippedLine(renderer);

      RECENT_BOOKS.books.clear();
      ASSERT_TRUE(draw(renderer));
      expectNoClippedLine(renderer);
      RECENT_BOOKS.books = {{"/book.epub", "Dune", "", ""}};
    }
  }
}

}  // namespace
