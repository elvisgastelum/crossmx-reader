// Compiles the unchanged Home and theme headers on the host and uses their values,
// so later reading-stats stories can test Home mapping and layout here.
#include <gtest/gtest.h>

#include <type_traits>

#include "activities/home/HomeActivity.h"
#include "components/CoverGridHomeUi.h"
#include "components/themes/BaseTheme.h"
#include "components/themes/lyra/Lyra3CoversTheme.h"
#include "components/themes/lyra/LyraTheme.h"
#include "components/themes/roundedraff/RoundedRaffTheme.h"

// HomeActivity: the type the Home stories extend.
static_assert(std::is_base_of_v<Activity, HomeActivity>);
static_assert(std::is_final_v<HomeActivity>);
static_assert(std::is_constructible_v<HomeActivity, GfxRenderer&, MappedInputManager&>);
static_assert(std::is_constructible_v<HomeActivity, GfxRenderer&, MappedInputManager&, HomeMenuItem, bool>);

// Theme hierarchy as UITheme sets it up.
static_assert(std::is_base_of_v<BaseTheme, LyraTheme>);
static_assert(std::is_base_of_v<LyraTheme, Lyra3CoversTheme>);
static_assert(std::is_base_of_v<BaseTheme, RoundedRaffTheme>);

TEST(HomeThemeHeaders, HomeMenuItemValuesAreUsable) {
  constexpr HomeMenuItem items[] = {HomeMenuItem::FILE_BROWSER, HomeMenuItem::LIBRARY,      HomeMenuItem::PLUGINS,
                                    HomeMenuItem::OPDS_BROWSER, HomeMenuItem::FILE_TRANSFER, HomeMenuItem::SETTINGS_MENU};
  for (const HomeMenuItem item : items) {
    EXPECT_NE(item, HomeMenuItem::NONE);
  }
  EXPECT_EQ(static_cast<int>(HomeMenuItem::NONE), 0);
}

TEST(HomeThemeHeaders, UIIconValuesAreUsable) {
  EXPECT_EQ(UIIcon::None, 0);
  EXPECT_EQ(UIIcon::Library, 9);
  EXPECT_EQ(UIIcon::Plugins, 10);
  EXPECT_EQ(UIIcon::Blocks, 15);
}

TEST(HomeThemeHeaders, CoverGridHomeConstants) {
  EXPECT_EQ(CoverGridHomeUi::GRID_COLUMNS, 3);
  EXPECT_EQ(CoverGridHomeUi::GRID_ROWS, 2);
  EXPECT_EQ(CoverGridHomeUi::MAX_BOOKS, 7);
  EXPECT_NE(CoverGridHomeUi::SlotTab::PLUGINS, CoverGridHomeUi::SlotTab::NONE);
}

TEST(HomeThemeHeaders, ClassicMetrics) {
  constexpr const ThemeMetrics& m = BaseMetrics::values;
  EXPECT_EQ(m.menuRowHeight, 45);
  EXPECT_EQ(m.listRowHeight, 30);
  EXPECT_EQ(m.homeTopPadding, 40);
  EXPECT_EQ(m.homeCoverHeight, 400);
}

TEST(HomeThemeHeaders, LyraMetrics) {
  constexpr const ThemeMetrics& m = LyraMetrics::values;
  EXPECT_EQ(m.menuRowHeight, 64);
  EXPECT_EQ(m.menuSpacing, 8);
  EXPECT_EQ(m.listRowHeight, 40);
  EXPECT_EQ(m.listRowRadius, 6);
  EXPECT_EQ(m.listInset, 20);
  EXPECT_EQ(m.headerUnderlineSize, 3);
  EXPECT_EQ(m.homeTopPadding, 56);
  EXPECT_EQ(m.homeCoverHeight, 226);
  EXPECT_EQ(m.homeRecentBooksCount, 1);
}

TEST(HomeThemeHeaders, Lyra3CoversMetrics) {
  constexpr const ThemeMetrics& m = Lyra3CoversMetrics::values;
  EXPECT_EQ(m.homeRecentBooksCount, 3);
  EXPECT_EQ(m.homeCoverTileHeight, 300);
  // Everything else comes from Lyra.
  EXPECT_EQ(m.menuRowHeight, LyraMetrics::values.menuRowHeight);
}

TEST(HomeThemeHeaders, RoundedRaffMetrics) {
  constexpr const ThemeMetrics& m = RoundedRaffMetrics::values;
  EXPECT_EQ(m.listRowHeight, 42);
  EXPECT_EQ(m.homeTopPadding, 80);
  EXPECT_EQ(m.homeCoverHeight, 300);
}

TEST(HomeThemeHeaders, RectHoldsItsValues) {
  const Rect r(1, 2, 3, 4);
  EXPECT_EQ(r.x, 1);
  EXPECT_EQ(r.y, 2);
  EXPECT_EQ(r.width, 3);
  EXPECT_EQ(r.height, 4);
}
