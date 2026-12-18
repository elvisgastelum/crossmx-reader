// Pins the Cover Grid tabs: count, icon position and the Home item each tap opens,
// with the reading-stats flag on (six tabs) and off (upstream five).
#include <gtest/gtest.h>

#include <vector>

#include "activities/home/HomeActivity.h"
#include "components/CoverGridHomeUi.h"

struct HomeMenuMappingPeer {
#if CROSSMX_READING_STATS
  // Cover Grid always shows the Reading Statistics tab. This matches
  // HomeActivity::readingStatsRow(), which needs an instance and is not called here.
  static HomeMenuItem toItem(int idx, HomeMenuItem slot) { return HomeActivity::indexToMenuItem(idx, slot, true); }
#else
  static HomeMenuItem toItem(int idx, HomeMenuItem slot) { return HomeActivity::indexToMenuItem(idx, slot); }
#endif
};

namespace {
using Item = HomeMenuItem;
using Slot = CoverGridHomeUi::SlotTab;

struct SlotCase {
  Slot tab;
  Item item;
};
// Same pairing as HomeActivity::onEnter uses for begin().
constexpr SlotCase kSlots[] = {
    {Slot::NONE, Item::NONE}, {Slot::PLUGINS, Item::PLUGINS}, {Slot::OPDS, Item::OPDS_BROWSER}};

// What the icon at each position stands for. Position 2 is the slot.
std::vector<Item> iconItems(Item slot) {
  return {Item::FILE_BROWSER,  Item::LIBRARY,      slot,
#if CROSSMX_READING_STATS
          Item::READING_STATS,
#endif
          Item::FILE_TRANSFER, Item::SETTINGS_MENU};
}

// Icon positions of the shown tabs, written out so a change to the math shows up here.
std::vector<int> expectedPositions(Slot slot) {
#if CROSSMX_READING_STATS
  if (slot == Slot::NONE) return {0, 1, 3, 4, 5};
  return {0, 1, 2, 3, 4, 5};
#else
  if (slot == Slot::NONE) return {0, 1, 3, 4};
  return {0, 1, 2, 3, 4};
#endif
}
}  // namespace

TEST(CoverGridTabs, TabCount) {
#if CROSSMX_READING_STATS
  EXPECT_EQ(CoverGridHomeUi::MAX_TABS, 6);
#else
  EXPECT_EQ(CoverGridHomeUi::MAX_TABS, 5);
#endif
  EXPECT_EQ(CoverGridHomeUi::tabCount(Slot::NONE), CoverGridHomeUi::MAX_TABS - 1);
  EXPECT_EQ(CoverGridHomeUi::tabCount(Slot::PLUGINS), CoverGridHomeUi::MAX_TABS);
  EXPECT_EQ(CoverGridHomeUi::tabCount(Slot::OPDS), CoverGridHomeUi::MAX_TABS);
}

TEST(CoverGridTabs, IconPositionKeepsSlotAtTwo) {
  for (const auto& slot : kSlots) {
    const std::vector<int> expected = expectedPositions(slot.tab);
    ASSERT_EQ(static_cast<int>(expected.size()), CoverGridHomeUi::tabCount(slot.tab));
    for (int i = 0; i < CoverGridHomeUi::tabCount(slot.tab); ++i) {
      EXPECT_EQ(CoverGridHomeUi::tabPosition(i, slot.tab), expected[i]) << "tab " << i;
    }
  }
}

// A tap on shown tab i reports books + i; HomeActivity removes the book count and maps
// the rest with indexToMenuItem. That item must match the icon drawn on the tab.
TEST(CoverGridTabs, TapOpensTheItemItsIconShows) {
  for (const auto& slot : kSlots) {
    const std::vector<Item> icons = iconItems(slot.item);
    const int count = CoverGridHomeUi::tabCount(slot.tab);
    for (int i = 0; i < count; ++i) {
      EXPECT_EQ(HomeMenuMappingPeer::toItem(i, slot.item), icons[CoverGridHomeUi::tabPosition(i, slot.tab)])
          << "tab " << i;
    }
    // Home's menu ends where the tabs end, so every tab has an item and no item lacks a tab.
    EXPECT_EQ(HomeMenuMappingPeer::toItem(count, slot.item), Item::NONE);
  }
}
