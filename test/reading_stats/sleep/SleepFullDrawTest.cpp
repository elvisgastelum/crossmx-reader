#include "SleepDrawFixture.h"
#include "readingstats/ui/SleepStyleFull.h"

// What drawSleepStyleFull() draws, through a renderer that records every text.

using namespace sleepdraw;

namespace {

using SleepFullDrawTest = SleepDrawTest;

bool draw(GfxRenderer& renderer) {
  return readingstats::drawSleepStyleFull(renderer, [] {});
}

TEST_F(SleepFullDrawTest, TheFiguresAddTheOtherReadersAndNameNoScope) {
  for (const bool other : {false, true}) {
    otherReader = other;
    GfxRenderer renderer(480, 800);
    ASSERT_TRUE(draw(renderer));
    EXPECT_TRUE(drew(renderer, other ? "1h 12m" : "42m"));  // today
    expectNoScopeText(renderer);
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
