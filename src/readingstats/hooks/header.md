# Header hooks

Long date centered on the header status strip, between the clock and the
battery (RST-18). It shows only when the clock is shown in the header.
`src/activities/library/LibraryListActivity.cpp:977` calls `applyHeaderStatus`
and `fui::header()` itself and is not hooked in this story, so its header shows
time and battery but no date.

| File | Line | Why |
| --- | --- | --- |
| src/components/themes/BaseTheme.cpp | 29 | Includes the header date helper. |
| src/components/themes/BaseTheme.cpp | 513 | Draws the date after `fui::header()` in `BaseTheme::drawHeader`. |
| src/components/CatalogScreens.cpp | 14 | Includes the header date helper. |
| src/components/CatalogScreens.cpp | 71 | Draws the date after `fui::header()` in `catalogScreenHeader`. |
