#pragma once

#if CROSSMX_READING_STATS

#include <algorithm>

#include "components/themes/BaseTheme.h"

// Paging of the Home menu in the list themes. The Reading Statistics row makes the
// menu taller than the space above the button hints in some themes, so rows that do
// not fit go to the next page. The page follows the selected row, so Down on the
// last row of a page opens the next one, like the other lists. Pure: no drawing.
namespace HomeMenuPaging {

struct Page {
  int top;     // y of the menu rect, below the cover tile
  int height;  // menu rect height: exactly `rows` row steps
  int rows;    // rows per page, at least 1
  int first;   // menu row shown at the top of this page
  int count;   // rows shown on this page
};

// rowHeight is the drawn row height (BaseTheme::getMenuRowHeight). selectedRow is
// the menu row index; a negative value (a cover is selected) shows the first page.
// Rows end at least verticalSpacing above the hints, which also covers the
// verticalSpacing that Classic adds above its first row.
inline Page pageFor(const ThemeMetrics& m, const int screenHeight, const int rowHeight, const int rowCount,
                    const int selectedRow) {
  Page page{};
  // Upstream left homeCoverTileHeight out of the menu height, so a theme that pages
  // by height (RoundedRaff) thought every row fitted.
  page.top = m.homeTopPadding + m.homeCoverTileHeight + m.homeMenuTopOffset;
  const int freeHeight = std::max(0, screenHeight - m.buttonHintsHeight - m.verticalSpacing - page.top);
  const int step = std::max(1, rowHeight + m.menuSpacing);
  // The last row needs no gap below it.
  page.rows = std::max(1, (freeHeight + m.menuSpacing) / step);
  // RoundedRaff pages again by rect.height / step; this height keeps the slice on one page.
  page.height = page.rows * step;
  const int row = std::clamp(selectedRow, 0, std::max(0, rowCount - 1));
  page.first = (row / page.rows) * page.rows;
  page.count = std::clamp(rowCount - page.first, 0, page.rows);
  return page;
}

}  // namespace HomeMenuPaging

#endif
