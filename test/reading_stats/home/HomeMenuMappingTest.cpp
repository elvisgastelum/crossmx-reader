// Pins HomeActivity's Home menu index mapping, including the upstream quirks, with
// the reading-stats flag on (extra row) and off (upstream order).
#include <gtest/gtest.h>

#include <vector>

#include "activities/home/HomeActivity.h"

struct HomeMenuMappingPeer {
#if CROSSMX_READING_STATS
  static int toIndex(HomeMenuItem item, HomeMenuItem slot, bool statsRow) {
    return HomeActivity::menuItemToIndex(item, slot, statsRow);
  }
  static HomeMenuItem toItem(int idx, HomeMenuItem slot, bool statsRow) {
    return HomeActivity::indexToMenuItem(idx, slot, statsRow);
  }
#else
  static int toIndex(HomeMenuItem item, HomeMenuItem slot, bool) { return HomeActivity::menuItemToIndex(item, slot); }
  static HomeMenuItem toItem(int idx, HomeMenuItem slot, bool) { return HomeActivity::indexToMenuItem(idx, slot); }
#endif
};

namespace {
using Item = HomeMenuItem;
constexpr Item kSlots[] = {Item::NONE, Item::PLUGINS, Item::OPDS_BROWSER};

std::vector<Item> expectedOrder(Item slot, bool statsRow) {
  std::vector<Item> order = {Item::FILE_BROWSER, Item::LIBRARY};
  if (slot != Item::NONE) order.push_back(slot);
#if CROSSMX_READING_STATS
  if (statsRow) order.push_back(Item::READING_STATS);
#endif
  order.push_back(Item::FILE_TRANSFER);
  order.push_back(Item::SETTINGS_MENU);
  return order;
}

int rowCount(Item slot, bool statsRow) {
  int rows = 0;
  while (HomeMenuMappingPeer::toItem(rows, slot, statsRow) != Item::NONE) ++rows;
  return rows;
}

// Checks the order, the row count (indexes before NONE) and the round trip for each row.
void expectMapping(Item slot, bool statsRow) {
  const std::vector<Item> order = expectedOrder(slot, statsRow);
  for (size_t i = 0; i < order.size(); ++i) {
    const int idx = static_cast<int>(i);
    EXPECT_EQ(HomeMenuMappingPeer::toItem(idx, slot, statsRow), order[i]) << "index " << idx;
    EXPECT_EQ(HomeMenuMappingPeer::toIndex(HomeMenuMappingPeer::toItem(idx, slot, statsRow), slot, statsRow), idx);
  }
  const int count = static_cast<int>(order.size());
  EXPECT_EQ(HomeMenuMappingPeer::toItem(count, slot, statsRow), Item::NONE);
  EXPECT_EQ(HomeMenuMappingPeer::toItem(count + 5, slot, statsRow), Item::NONE);
  EXPECT_EQ(HomeMenuMappingPeer::toItem(-1, slot, statsRow), Item::NONE);
  EXPECT_EQ(rowCount(slot, statsRow), count);
}
}  // namespace

#if CROSSMX_READING_STATS
TEST(HomeMenuMapping, StatsRowOrderCountAndRoundTrip) {
  for (const Item slot : kSlots) {
    expectMapping(slot, true);
    const int rows = slot == Item::NONE ? 5 : 6;
    EXPECT_EQ(rowCount(slot, true), rows);
  }
}

// Without the row (statsRow false) the tables keep the upstream order.
TEST(HomeMenuMapping, NoStatsRowKeepsUpstreamOrder) {
  for (const Item slot : kSlots) {
    expectMapping(slot, false);
    EXPECT_EQ(rowCount(slot, false), slot == Item::NONE ? 4 : 5);
    EXPECT_EQ(HomeMenuMappingPeer::toIndex(Item::READING_STATS, slot, false), 0);
  }
}

TEST(HomeMenuMapping, RecentBookOffsetIsRemovedAgain) {
  for (const Item slot : kSlots) {
    for (int recent = 0; recent <= 1; ++recent) {
      const int selector = recent + HomeMenuMappingPeer::toIndex(Item::READING_STATS, slot, true);
      EXPECT_EQ(HomeMenuMappingPeer::toItem(selector - recent, slot, true), Item::READING_STATS);
    }
  }
}
#endif

TEST(HomeMenuMapping, UpstreamOrderAndQuirks) {
  for (const Item slot : kSlots) {
    expectMapping(slot, false);
    EXPECT_EQ(rowCount(slot, false), slot == Item::NONE ? 4 : 5);
  }
  // File Transfer also opens OPDS, so OPDS without its slot lands on File Transfer.
  EXPECT_EQ(HomeMenuMappingPeer::toIndex(Item::OPDS_BROWSER, Item::NONE, false),
            HomeMenuMappingPeer::toIndex(Item::FILE_TRANSFER, Item::NONE, false));
  EXPECT_EQ(HomeMenuMappingPeer::toIndex(Item::PLUGINS, Item::NONE, false), 0);
}
