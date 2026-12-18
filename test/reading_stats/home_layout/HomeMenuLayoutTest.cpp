// Checks the Home menu paging in every list theme on a 480x800 X4 portrait screen: rows stay
// above the button hints, pages split the rows cleanly and the row order is as expected.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "activities/home/HomeActivity.h"
#include "components/themes/BaseTheme.h"
#include "components/themes/lyra/Lyra3CoversTheme.h"
#include "components/themes/lyra/LyraTheme.h"
#include "components/themes/roundedraff/RoundedRaffTheme.h"
#include "readingstats/ui/HomeMenuPage.h"
#include "ubuntu_12_regular.h"

struct HomeMenuMappingPeer {
  static HomeMenuItem toItem(int idx, HomeMenuItem slot, bool statsRow) {
    return HomeActivity::indexToMenuItem(idx, slot, statsRow);
  }
};

namespace {
using Item = HomeMenuItem;

constexpr int kScreenHeight = 800;
constexpr Item kSlots[] = {Item::NONE, Item::PLUGINS, Item::OPDS_BROWSER};

struct ThemeCase {
  const char* name;
  ThemeMetrics metrics;
  int rowHeight;      // drawn row height
  int firstRowInset;  // gap between the menu rect top and the first row
  int rowsPerPage;
  int pagesNoSlot;  // page count with no recent book
  int pagesSlot;
};

// RoundedRaff row height: copy of RoundedRaffTheme::getMenuRowHeight (line height + 20).
// Its title font UI_12 is ubuntu_12 in src/main.cpp.
const ThemeCase kThemes[] = {
    // Classic: BaseTheme::drawButtonMenu adds verticalSpacing above the first row.
    {"Classic", BaseMetrics::values, BaseMetrics::values.menuRowHeight, BaseMetrics::values.verticalSpacing, 5, 1, 2},
    {"Lyra", LyraMetrics::values, LyraMetrics::values.menuRowHeight, 0, 6, 1, 1},
    {"Lyra3Covers", Lyra3CoversMetrics::values, Lyra3CoversMetrics::values.menuRowHeight, 0, 5, 1, 2},
    {"RoundedRaff", RoundedRaffMetrics::values, ubuntu_12_regular.advanceY + 20, 0, 5, 1, 2},
};

// Menu items in order, as HomeActivity maps them (Reading Statistics row on).
std::vector<Item> mappedItems(Item slot) {
  std::vector<Item> items;
  for (int i = 0; HomeMenuMappingPeer::toItem(i, slot, true) != Item::NONE; ++i) {
    items.push_back(HomeMenuMappingPeer::toItem(i, slot, true));
  }
  return items;
}

int indexOf(const std::vector<Item>& items, Item item) {
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i] == item) return static_cast<int>(i);
  }
  return -1;
}

void checkCase(const ThemeCase& theme, Item slot, bool recent) {
  const ThemeMetrics& m = theme.metrics;
  const std::vector<Item> items = mappedItems(slot);
  const bool continueRow = recent && m.homeContinueReadingInMenu;
  const int rowCount = static_cast<int>(items.size()) + (continueRow ? 1 : 0);
  const int offset = continueRow ? 1 : 0;
  const int step = theme.rowHeight + m.menuSpacing;
  const int hintsTop = kScreenHeight - m.buttonHintsHeight;
  EXPECT_EQ(hintsTop, 760);

  // Row order: Reading Statistics follows Library, with only the optional slot between.
  const int library = indexOf(items, Item::LIBRARY) + offset;
  const int stats = indexOf(items, Item::READING_STATS) + offset;
  const int transfer = indexOf(items, Item::FILE_TRANSFER) + offset;
  const int settings = indexOf(items, Item::SETTINGS_MENU) + offset;
  EXPECT_EQ(stats, library + 1 + (slot != Item::NONE ? 1 : 0));
  EXPECT_EQ(transfer, stats + 1);
  EXPECT_EQ(settings, transfer + 1);
  EXPECT_EQ(settings, rowCount - 1);

  const int firstSelected = (recent && !m.homeContinueReadingInMenu) ? -1 : 0;
  for (int sel = firstSelected; sel < rowCount; ++sel) {
    SCOPED_TRACE("selectedRow " + std::to_string(sel));
    const auto page = HomeMenuPaging::pageFor(m, kScreenHeight, theme.rowHeight, rowCount, sel);
    EXPECT_GE(page.count, 1);
    if (sel >= 0) {
      EXPECT_LE(page.first, sel);
      EXPECT_LT(sel, page.first + page.count);
    } else {
      EXPECT_EQ(page.first, 0);
    }
    for (int i = 0; i < page.count; ++i) {
      const int bottom = page.top + theme.firstRowInset + i * step + theme.rowHeight;
      EXPECT_LT(bottom, hintsTop) << "row " << i << " on the page";
    }
    // RoundedRaff pages again by rect height; the slice must stay on one page.
    EXPECT_EQ(page.height / step, page.rows);
    EXPECT_EQ(page.rows, theme.rowsPerPage);
  }

  // Pages partition the rows: each row is on exactly one page and its page starts at `first`.
  std::vector<int> seen(rowCount, 0);
  int pages = 0;
  for (int first = 0; first < rowCount; first += theme.rowsPerPage) {
    ++pages;
    const auto page = HomeMenuPaging::pageFor(m, kScreenHeight, theme.rowHeight, rowCount, first);
    EXPECT_EQ(page.first, first);
    for (int row = page.first; row < page.first + page.count; ++row) {
      ASSERT_LT(row, rowCount);
      ++seen[row];
      EXPECT_EQ(HomeMenuPaging::pageFor(m, kScreenHeight, theme.rowHeight, rowCount, row).first, first);
    }
  }
  for (int row = 0; row < rowCount; ++row) EXPECT_EQ(seen[row], 1) << "row " << row;

  // Pinned page count.
  const bool oneRecentOrSlot = recent || slot != Item::NONE;
  const int expectedPages = std::string(theme.name) == "RoundedRaff"
                                ? (oneRecentOrSlot ? 2 : 1)
                                : (slot == Item::NONE ? theme.pagesNoSlot : theme.pagesSlot);
  EXPECT_EQ(pages, expectedPages);
}
}  // namespace

TEST(ReadingStatsHomeLayout, EveryThemeSlotAndRecentBook) {
  for (const ThemeCase& theme : kThemes) {
    for (const Item slot : kSlots) {
      for (int recent = 0; recent <= 1; ++recent) {
        SCOPED_TRACE(std::string("theme ") + theme.name + ", slot " + std::to_string(static_cast<int>(slot)) +
                     ", recent " + std::to_string(recent));
        checkCase(theme, slot, recent != 0);
      }
    }
  }
}
