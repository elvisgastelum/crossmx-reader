# Sleep hooks

Stats on Sleep Screen (RST-27). The choice is stored by
`src/readingstats/SleepStats.h` in its own file, so the upstream Sleep Screen
setting is never changed.

| File | Line | Why |
| --- | --- | --- |
| src/activities/boot_sleep/SleepActivity.cpp | 35 | Includes the sleep-stats choice and the Full stats page. |
| src/activities/boot_sleep/SleepActivity.cpp | 800 | Draws the chosen stats page instead of the Sleep Screen mode; Off keeps the upstream mode. |

## Order in `SleepActivity::onEnter`

Quick Resume and the two transparent modes return before the hook, so they
keep precedence over a stats page. The hook runs after the "Entering sleep"
popup, in portrait. When the page cannot be drawn (stats cache unreadable or
memory short), the upstream mode switch runs as if the choice were Off. Like
the upstream modes, the page is drawn after a clean to white
(`renderBlankSleepScreen`), so the previous page does not ghost through.

A new style adds its `case` to the hook's `switch`. Cover + band is not offered
in the menu yet; a file that holds it falls back to the upstream mode.

## Cost

The Full page runs `StatsCache::update()` first, so today's figure includes
the session just flushed. That usually reads only the new log lines. When the
cache must be rebuilt (missing, other version, log replaced), it reads the
whole log, and sleep waits for it once.

## Choice file

`/.crosspoint/reading_stats_sleep.bin`, 2 bytes: version (`1`), then the style
(`0` Off, `1` Full, `2` Cover + band). A missing or short file, another version
or an unknown style reads as Off. Style numbers are stored, so they are never
renumbered.
