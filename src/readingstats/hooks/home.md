# Home hooks

Reading Statistics row on Home in the list themes, and its menu (RST-16).

| File | Line | Why |
| --- | --- | --- |
| src/activities/ActivityManager.h | 21 | Adds the `HomeMenuItem::READING_STATS` value. |
| src/activities/ActivityManager.h | 107 | Declares `goToReadingStats()`. |
| src/activities/ActivityManager.cpp | 38 | Includes the Reading Statistics menu activity. |
| src/activities/ActivityManager.cpp | 330 | Opens the Reading Statistics menu from Home. |
| src/activities/home/HomeActivity.h | 29 | Shows the row in list themes only; Cover Grid has no tab for it yet. |
| src/activities/home/HomeActivity.h | 52 | Lets the host test call the private index tables. |
| src/activities/home/HomeActivity.h | 57 | Adds the row flag to `menuItemToIndex`. |
| src/activities/home/HomeActivity.h | 70 | Maps `READING_STATS` to its index after the optional slot. |
| src/activities/home/HomeActivity.h | 83 | Adds the row flag to `indexToMenuItem`. |
| src/activities/home/HomeActivity.h | 92 | Maps the index after the optional slot to `READING_STATS`. |
| src/activities/home/HomeActivity.h | 106 | Declares `onReadingStatsOpen()`. |
| src/activities/home/HomeActivity.cpp | 42 | Counts the row in `getMenuItemCount`. |
| src/activities/home/HomeActivity.cpp | 307 | Passes the row flag when Home selects its initial row. |
| src/activities/home/HomeActivity.cpp | 375 | Passes the row flag and opens the menu on Confirm. |
| src/activities/home/HomeActivity.cpp | 625 | Adds the row label and icon before File Transfer. |
| src/activities/home/HomeActivity.cpp | 691 | Defines `onReadingStatsOpen()`. |

## Order

File Browser, Library, the optional Plugins/OPDS slot, Reading Statistics,
File Transfer, Settings. Placing the row after the slot keeps the slot at
index 2. Cover Grid keeps the upstream order until it gets its own tab
(RST-20). `test/reading_stats/home/` pins the order with the flag on and off.
