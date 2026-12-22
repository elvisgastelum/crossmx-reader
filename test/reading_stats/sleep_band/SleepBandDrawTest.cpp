#include "SleepDrawFixture.h"
#include "readingstats/ui/SleepStyleBand.h"

// What drawSleepStyleBand() draws, through a renderer that records every text.

using namespace sleepdraw;

namespace {

using readingstats::SleepBandImage;
using readingstats::SleepBandResult;
using SleepBandDrawTest = SleepDrawTest;

// hasCover: the cover path shows a frame with the band in it, as SleepActivity does.
SleepBandResult draw(GfxRenderer& renderer, const bool hasCover) {
  return readingstats::drawSleepStyleBand(
      renderer, SleepBandImage::Cover, "/book.epub",
      [&] {
        if (hasCover) readingstats::drawSleepBand(renderer);
      },
      [] {});
}

// The top of the band: the white fill is the first shape it draws.
int bandTop(const GfxRenderer& renderer) { return renderer.shapes.empty() ? 0 : renderer.shapes.front().y; }

TEST_F(SleepBandDrawTest, TheFiguresAddTheOtherReadersAndNameNoScope) {
  for (const bool other : {false, true}) {
    otherReader = other;
    GfxRenderer renderer(480, 800);
    ASSERT_EQ(SleepBandResult::Shown, draw(renderer, true));
    EXPECT_TRUE(drew(renderer, other ? "1h 12m" : "42m"));  // today
    expectNoScopeText(renderer);
  }
}

TEST_F(SleepBandDrawTest, NoLineIsClippedOnEitherScreenShape) {
  for (const auto [width, height] : kScreens) {
    for (const Language language : kLanguages) {
      I18N.setLanguage(language);
      GfxRenderer renderer(width, height);
      ASSERT_EQ(SleepBandResult::Shown, draw(renderer, true));
      EXPECT_TRUE(drew(renderer, tr(STR_RS_ESTIMATED_NOTE)));
      EXPECT_TRUE(drew(renderer, "64%"));
      expectNoClippedLine(renderer, bandTop(renderer));
    }
  }
}

TEST_F(SleepBandDrawTest, AMissingCoverShowsOnlyTheNoCoverText) {
  for (const auto [width, height] : kScreens) {
    for (const Language language : kLanguages) {
      I18N.setLanguage(language);
      GfxRenderer renderer(width, height);
      ASSERT_EQ(SleepBandResult::Drawn, draw(renderer, false));
      std::string shown;
      for (const auto& line : renderer.texts) shown += (shown.empty() ? "" : " ") + line.text;
      EXPECT_EQ(tr(STR_RS_SLEEP_NO_COVER), shown);
      expectNoClippedLine(renderer, bandTop(renderer));
    }
  }
}

}  // namespace
