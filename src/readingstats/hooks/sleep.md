# Sleep hooks

Stats styles of the sleep screen (RST-27, Cover + band in RST-29, Custom +
band and the move to Display > Sleep Screen in RST-46, and "Set as sleep
screen" keeps statistics in RST-49, see [settings.md](settings.md)). The
style is stored by
`src/readingstats/SleepStats.h` in its own file, so upstream `sleepScreen`
keeps its values 0..8.

| File | Line | Why |
| --- | --- | --- |
| src/activities/boot_sleep/SleepActivity.h | 14 | Declares the redraw of the stats page after Sync On Sleep dated sessions (IRS-15). |
| src/activities/boot_sleep/SleepActivity.h | 32 | Declares the stats page drawing shared by `onEnter` and the redraw (IRS-15). |
| src/activities/boot_sleep/SleepActivity.cpp | 35 | Includes the sleep-stats style, the Full stats page and the band styles. |
| src/activities/boot_sleep/SleepActivity.cpp | 801 | Draws the chosen stats page instead of the Sleep Screen mode; Off keeps the upstream mode. |
| src/activities/boot_sleep/SleepActivity.cpp | 825 | The stats page drawing, shared by `onEnter` and the redraw after Sync On Sleep dated sessions (IRS-15). |
| src/activities/boot_sleep/SleepActivity.cpp | 927 | Custom + band: without a custom image, only cleans to white so the band page follows. |
| src/activities/boot_sleep/SleepActivity.cpp | 992 | Band styles: draw the band into the B/W image frame before any refresh. |
| src/activities/boot_sleep/SleepActivity.cpp | 1050 | Band styles: keep the band black and white in each gray-plane pass. |
| src/activities/boot_sleep/SleepActivity.cpp | 1183 | Cover + band: without a cover, only cleans to white so the band page follows. |
| src/activities/util/BmpViewerActivity.cpp | 21 | Includes the sleep-stats style for "Set as sleep screen". |
| src/activities/util/BmpViewerActivity.cpp | 437 | "Set as sleep screen": Statistics or Cover + Statistics becomes Custom + Statistics before upstream sets Custom. |

## Order in `SleepActivity::onEnter`

Quick Resume and the two transparent modes return before the hook, so they
keep precedence over a stats page. The hook runs after the "Entering sleep"
popup, in portrait. When the page cannot be drawn (stats cache unreadable or
memory short), the upstream mode switch runs as if the choice were Off. Like
the upstream modes, the page is drawn after a clean to white
(`renderBlankSleepScreen`), so the previous page does not ghost through.

A new style adds its `case` to the hook's `switch`.

## Redraw after Sync On Sleep (IRS-15)

Sync On Sleep runs after the sleep screen is drawn, and dates the held
sessions first, so the page can show figures from before the dating. When
dating moved sessions into the log (`dating::Result::published`),
`enterDeepSleep` draws the stats page once more, after `syncBookOnSleep`
returned and Wi-Fi is off, so after every `FrameBufferLoan` scope on every board (a loan hands
back a white buffer, so the whole page is drawn). It builds a `SleepActivity`
on the stack and calls `redrawStatsSleepScreen()` under the render lock: the
same drawing as `onEnter`, without the popup. `SleepStats::redrawAfterDating`
decides it: never when nothing moved, never for Quick Resume (chosen, or after a
timeout), and never for a mode or style that shows no stats page. It costs a
clean refresh and a page refresh, only on those sleeps.

## Cover + band and Custom + band

Cover + band draws the cover through upstream `renderCoverSleepScreen`, and
Custom + band draws the custom image through upstream
`renderCustomSleepScreen`, not copies. While they run, the band is active and
these hooks add it:

- `renderBitmapSleepScreen` draws the band into the B/W frame after the image
  (and after the inverted filter), so the clean to white and the single page
  refresh stay upstream's.
- In each gray-plane pass the band is drawn again: absolute planes hold gray
  levels, so the band is redrawn in black and white; overlay planes hold gray
  masks, so the band area is cleared to `00`. The band never gets gray.
- `renderCoverSleepScreen` without a cover only cleans to white instead of
  drawing its fallback mode. The band page follows: a white screen with the
  band saying `STR_RS_SLEEP_NO_COVER`. A book that cannot be loaded gets the
  same text, as there is no string for it. A cover file that fails while it is
  drawn is shown half drawn first, then the same page: two refreshes, rare.
- `renderCustomSleepScreen` without a usable image (no `/sleep.bmp`, nothing in
  `/.sleep` or `/sleep`) only cleans to white instead of drawing the default
  screen. The band page follows, saying `STR_RS_SLEEP_NO_IMAGE`.

Custom + band needs no book: without one the band shows today and the streak,
with no book percent. Without an open book Cover + band does not try the cover:
the screen is cleaned to white and the band says `STR_RS_SLEEP_NO_BOOK`.
Today and the streak need a known time, on every board: trusted, or estimated
from the restored last-known time (IRS-14). While the time is estimated, the
Full page and the band add one line, `STR_RS_ESTIMATED_NOTE`. Never synced,
they hide today and the streak, show only the book percent and add
`STR_RS_NEVER_SYNCED_NOTE`; with no figure at all the band shows
`STR_SLEEPING`. The transparent Sleep
Screen modes return before the hook, so the band never meets the overlay gray
passes. The band covers the bottom of the image: the image keeps upstream's
placement.

## Set as sleep screen

The file browser's "Set as sleep screen" sets upstream `sleepScreen` to Custom,
but the stats style is stored apart. With Statistics or Cover + Statistics
chosen, the picked image would never show. RST-49 adds one hook before the
upstream line: `SleepStats::keepStatsWithSleepImage()` stores Custom + band
when Statistics or Cover + Statistics shows, so the image shows with the band.

Custom + Statistics stays. Every other option becomes plain Custom, as
upstream. A style left under Quick Resume or a transparent mode (the web
settings page does not clear it) is cleared, so the image shows. The hook is
skipped where upstream leaves `sleepScreen` alone: a BMP or PNG picked in a
transparent mode. The mapping is `SleepStats::styleForSleepImage()`.

The style is written only when it changes. When that write fails, the old
style stays and the stats page may still show. Flag-off builds keep upstream's
line only.

## Cost

Every style runs `StatsCache::update()` first, so today's figure includes
the session just flushed. That usually reads only the new log lines. When the
cache must be rebuilt (missing, other version, log replaced), it reads the
whole log, and sleep waits for it once. The band styles free the stats summary
(about 4.5 KB) before the image is decoded and keep only the band text (under
200 bytes) until the image is shown.

## Choice file

`/.crosspoint/reading_stats_sleep.bin`, 2 bytes: version (`1`), then the style
(`0` Off, `1` Full, `2` Cover + band, `3` Custom + band). A missing or short
file, another version or an unknown style reads as Off. Style numbers are
stored, so they are never renumbered. RST-46 appended `3` and kept version `1`:
the layout did not change, and an older build reads `3` as Off.
