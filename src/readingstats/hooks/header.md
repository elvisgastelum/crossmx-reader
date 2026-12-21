# Header hooks

Long date centered on the header status strip, between the clock and the
battery (RST-18). It shows only when the clock is shown in the header.
The Library list builds its own header (RST-45). Its touch icons (back, search,
refresh) sit in the row below the status strip, so the date cannot overlap
them; `test/reading_stats/header/HeaderDateTest.cpp` checks this.

## Clock display

`src/readingstats/ClockDisplay.h` is the one predicate and formatter for the
status bar clock, the header clock and the Library header date (IRS-16):

- A board without a clock chip shows a text per time state (list below) and shows
  nothing while never synced. The text is `localtime_r` of `Info::knownNow` (the raw
  `time()`, or the manual time) with the clock format and the timezone set by
  `timezones::applyToClock()`; it never comes from `trustedNow()`.
- A chip board is always shown and read from the chip, except that with a manual offset in
  effect it shows the manual time. While a chip-board manual record holds the chip back and
  no offset is in effect (the check is done and the chip write is due), it shows the known
  time as a board without a chip does.
- `halClock.formatTime()` and `localTime()` stay chip-only. A time or date read from the
  chip is never marked; a manual time over a chip is marked like any manual time.

The texts depend on the clock policy (`clockPolicy::keepsClock()`):

- Trusted: `13:00` and `December 20, 2026`, policy on or off.
- Drifting (policy on only): `~13:00` and `December 20, 2026`.
- Set by hand: `13:00` with the policy off, `~13:00` with it on; `December 20, 2026` in both.
- Estimated after a battery cut: with the policy off the hour is hidden and the date is
  `December 20, 2026`; with it on, `--:--` and `~December 20, 2026`.
- Never synced: no hour and no date, policy on or off.

How the texts are built:

- `clockDisplay::formatTime()` builds the hour for the header, the reader status bar, the
  Sync clock now row and the sync result. After a cut the row reads `--:--` with the policy
  on and "Not Set" with it off.
- `HeaderDate::formatText()` builds the date, in the date format of the language. Only the
  header shows it.
- The longest hour text is `~12:00 PM`: 10 bytes with the NUL, `clockDisplay::TEXT_SIZE`.
  Every buffer that takes the text from `clockDisplay::formatTime()` has at least that size.
- `~` and `--:--` are not translated. No icon is added to the header or to the status bar.

| File | Line | Why |
| --- | --- | --- |
| src/components/themes/BaseTheme.cpp | 29 | Includes the header date helper. |
| src/components/themes/BaseTheme.cpp | 518 | Draws the date after `fui::header()` in `BaseTheme::drawHeader`. |
| src/components/themes/BaseTheme.cpp | 404 | Header clock text from `clockDisplay::formatTime()` instead of the chip-only `halClock.formatTime()`; checks that the buffer holds the longest text. |
| src/components/themes/BaseTheme.cpp | 884 | Status bar text lane counts the clock through `clockDisplay::shown()`. |
| src/components/themes/BaseTheme.cpp | 991 | Status bar clock text from `clockDisplay::formatTime()`, in a buffer of `clockDisplay::TEXT_SIZE`. |
| src/components/CatalogScreens.cpp | 14 | Includes the header date helper. |
| src/components/CatalogScreens.cpp | 71 | Draws the date after `fui::header()` in `catalogScreenHeader`. |
| src/activities/library/LibraryListActivity.cpp | 29 | Includes the header date helper. |
| src/activities/library/LibraryListActivity.cpp | 1010 | Draws the date after `fui::header()` in `LibraryListActivity::buildHeader`. |
