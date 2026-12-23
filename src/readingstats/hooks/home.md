# Home hooks

Reading Statistics row on Home, and its menu (RST-16). Cover Grid shows the
same entry as a tab; see [cover_grid.md](cover_grid.md). The menu is the
statistics hub; its three rows show on every board, Reading Rhythm included (IRS-14): it follows the time state,
not a clock chip. The sync icon in its header (SV2-25) needs no hook: the hub builds its own header, as the Library does,
from `applyHeaderStatus()` and `headerBand()`.

There is one hub (`ReadingStatsMenuActivity`), with no screen per device: Home opens it directly. It shows the figures of
this reader plus the other readers' from the last sync, a 12-week heat map, and the rows Timeline, Finished Books and
Reading Rhythm. The sync icon runs the manual sync ([sync.md](sync.md#shared-sync-process-sv2-3)); Back cancels it. The
former This Device and All Devices screens are gone (SV2-29); the hooks below did not change for that.

| File | Line | Why |
| --- | --- | --- |
| src/activities/ActivityManager.h | 22 | Adds the `HomeMenuItem::READING_STATS` value. |
| src/activities/ActivityManager.h | 111 | Declares `goToReadingStats()`. |
| src/activities/ActivityManager.cpp | 39 | Includes the Reading Statistics menu activity. |
| src/activities/ActivityManager.cpp | 347 | Opens the Reading Statistics menu from Home. |
| src/activities/home/HomeActivity.h | 29 | Shows the row in every Home layout; Cover Grid shows it as a tab (RST-20). |
| src/activities/home/HomeActivity.h | 52 | Lets the host test call the private index tables. |
| src/activities/home/HomeActivity.h | 57 | Adds the row flag to `menuItemToIndex`. |
| src/activities/home/HomeActivity.h | 70 | Maps `READING_STATS` to its index after the optional slot. |
| src/activities/home/HomeActivity.h | 83 | Adds the row flag to `indexToMenuItem`. |
| src/activities/home/HomeActivity.h | 92 | Maps the index after the optional slot to `READING_STATS`. |
| src/activities/home/HomeActivity.h | 106 | Declares `onReadingStatsOpen()`. |
| src/activities/home/HomeActivity.cpp | 42 | Counts the row in `getMenuItemCount`. |
| src/activities/home/HomeActivity.cpp | 310 | Passes the row flag when Home selects its initial row. |
| src/activities/home/HomeActivity.cpp | 378 | Passes the row flag and opens the menu on Confirm. |
| src/activities/home/HomeActivity.cpp | 628 | Adds the row label and icon before File Transfer. |
| src/activities/home/HomeActivity.cpp | 694 | Defines `onReadingStatsOpen()`. |

## Order

File Browser, Library, the optional Plugins/OPDS slot, Reading Statistics,
File Transfer, Settings. Placing the row after the slot keeps the slot at
index 2. Cover Grid uses the same order for its tabs (see
[cover_grid.md](cover_grid.md)). `test/reading_stats/home/` pins the order
with the flag on and off.
