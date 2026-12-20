# Header hooks

Long date centered on the header status strip, between the clock and the
battery (RST-18). It shows only when the clock is shown in the header.
The Library list builds its own header (RST-45). Its touch icons (back, search,
refresh) sit in the row below the status strip, so the date cannot overlap
them; `test/reading_stats/header/HeaderDateTest.cpp` checks this.

## Clock display

`src/readingstats/ClockDisplay.h` is the one predicate and formatter for the
status bar clock, the header clock and the Library header date (IRS-16):

- A board without a clock chip shows the time when `timeState` says trusted or
  estimated, and hides it while never synced. The text is `localtime_r` of the
  raw `time()` (`Info::knownNow`) with the clock format and the timezone set by
  `timezones::applyToClock()`; it never comes from `trustedNow()`.
- A chip board is always shown and read from the chip, except that with a manual offset in
  effect it shows the manual time. While a chip-board manual record holds the chip back and
  no offset is in effect (the check is done and the chip write is due), it shows the known
  time as a board without a chip does.
- `halClock.formatTime()` and `localTime()` stay chip-only.

| File | Line | Why |
| --- | --- | --- |
| src/components/themes/BaseTheme.cpp | 29 | Includes the header date helper. |
| src/components/themes/BaseTheme.cpp | 517 | Draws the date after `fui::header()` in `BaseTheme::drawHeader`. |
| src/components/themes/BaseTheme.cpp | 404 | Header clock text from `clockDisplay::formatTime()` instead of the chip-only `halClock.formatTime()`. |
| src/components/themes/BaseTheme.cpp | 883 | Status bar text lane counts the clock through `clockDisplay::shown()`. |
| src/components/themes/BaseTheme.cpp | 990 | Status bar clock text from `clockDisplay::formatTime()`. |
| src/components/CatalogScreens.cpp | 14 | Includes the header date helper. |
| src/components/CatalogScreens.cpp | 71 | Draws the date after `fui::header()` in `catalogScreenHeader`. |
| src/activities/library/LibraryListActivity.cpp | 29 | Includes the header date helper. |
| src/activities/library/LibraryListActivity.cpp | 1010 | Draws the date after `fui::header()` in `LibraryListActivity::buildHeader`. |
