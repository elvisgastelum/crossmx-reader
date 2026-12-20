# Header hooks

Long date centered on the header status strip, between the clock and the
battery (RST-18). It shows only when the clock is shown in the header.
The Library list builds its own header (RST-45). Its touch icons (back, search,
refresh) sit in the row below the status strip, so the date cannot overlap
them; `test/reading_stats/header/HeaderDateTest.cpp` checks this.

| File | Line | Why |
| --- | --- | --- |
| src/components/themes/BaseTheme.cpp | 29 | Includes the header date helper. |
| src/components/themes/BaseTheme.cpp | 512 | Draws the date after `fui::header()` in `BaseTheme::drawHeader`. |
| src/components/CatalogScreens.cpp | 14 | Includes the header date helper. |
| src/components/CatalogScreens.cpp | 71 | Draws the date after `fui::header()` in `catalogScreenHeader`. |
| src/activities/library/LibraryListActivity.cpp | 29 | Includes the header date helper. |
| src/activities/library/LibraryListActivity.cpp | 1010 | Draws the date after `fui::header()` in `LibraryListActivity::buildHeader`. |
