# Sleep hooks

Stats on Sleep Screen (RST-27, Cover + band in RST-29). The choice is stored by
`src/readingstats/SleepStats.h` in its own file, so the upstream Sleep Screen
setting is never changed.

| File | Line | Why |
| --- | --- | --- |
| src/activities/boot_sleep/SleepActivity.cpp | 35 | Includes the sleep-stats choice, the Full stats page and the Cover + band style. |
| src/activities/boot_sleep/SleepActivity.cpp | 801 | Draws the chosen stats page instead of the Sleep Screen mode; Off keeps the upstream mode. |
| src/activities/boot_sleep/SleepActivity.cpp | 963 | Cover + band: draws the band into the B/W cover frame before any refresh. |
| src/activities/boot_sleep/SleepActivity.cpp | 1021 | Cover + band: keeps the band black and white in each gray-plane pass. |
| src/activities/boot_sleep/SleepActivity.cpp | 1154 | Cover + band: without a cover, only cleans to white so the band page follows. |

## Order in `SleepActivity::onEnter`

Quick Resume and the two transparent modes return before the hook, so they
keep precedence over a stats page. The hook runs after the "Entering sleep"
popup, in portrait. When the page cannot be drawn (stats cache unreadable or
memory short), the upstream mode switch runs as if the choice were Off. Like
the upstream modes, the page is drawn after a clean to white
(`renderBlankSleepScreen`), so the previous page does not ghost through.

A new style adds its `case` to the hook's `switch`.

## Cover + band

The style draws the cover through upstream `renderCoverSleepScreen`, not a
copy. While it runs, the band is active and three hooks add it:

- `renderBitmapSleepScreen` draws the band into the B/W frame after the cover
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

Without an open book the cover is not tried: the screen is cleaned to white and
the band says `STR_RS_SLEEP_NO_BOOK`. Without a clock the band hides today and
the streak and shows only the book percent; with no figure at all it shows
`STR_SLEEPING`. The transparent Sleep Screen modes return before the hook, so
the band never meets the overlay gray passes. The band covers the bottom of the
cover: the cover keeps upstream's placement.

## Cost

Both styles run `StatsCache::update()` first, so today's figure includes
the session just flushed. That usually reads only the new log lines. When the
cache must be rebuilt (missing, other version, log replaced), it reads the
whole log, and sleep waits for it once. Cover + band frees the stats summary
(about 4.5 KB) before the cover is decoded and keeps only the band text (under
200 bytes) until the cover is shown.

## Choice file

`/.crosspoint/reading_stats_sleep.bin`, 2 bytes: version (`1`), then the style
(`0` Off, `1` Full, `2` Cover + band). A missing or short file, another version
or an unknown style reads as Off. Style numbers are stored, so they are never
renumbered.
