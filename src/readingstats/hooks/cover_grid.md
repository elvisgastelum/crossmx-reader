# Cover Grid hooks

Reading Statistics tab on the Cover Grid Home (RST-20). It reuses the Home
menu mapping and the menu activity from RST-16 ([home.md](home.md)).

| File | Line | Why |
| --- | --- | --- |
| src/components/CoverGridHomeUi.h | 25 | Raises the tab count from five to six. |
| src/components/CoverGridHomeUi.cpp | 17 | Includes the reading-stats icon header for the tab bar. |
| src/components/CoverGridHomeUi.cpp | 294 | Uses a six-icon table with the 32 px Reading Statistics icon after the slot. |

## Order

File Browser, Library, the optional Plugins/OPDS slot, Reading Statistics,
File Transfer, Settings, the same as the list themes. The slot stays at icon
position 2, so the slot math is unchanged. `test/reading_stats/cover_grid/`
pins the tab count, icon positions and tap mapping with the flag on and off.

## Unmarked change

The upstream slot math in `drawTabs` moved, unchanged, into the
`CoverGridHomeUi::tabCount` and `tabPosition` helpers in the header, so the
host test can call them without a renderer. They carry no marker because they
behave the same with the flag off. On an upstream merge that touches
`drawTabs`, apply the change to these helpers.

`HomeActivity::readingStatsRow()` now always returns true, since every Home
layout shows the entry. Its call sites in `HomeActivity.cpp` stay as they are
for now; removing them is a later cleanup.
