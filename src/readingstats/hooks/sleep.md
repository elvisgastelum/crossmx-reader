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
memory short), the upstream mode switch runs as if the choice were Off.

A new style adds its `case` to the hook's `switch`. Cover + band falls back to
the upstream mode until its style exists.

## Choice file

`/.crosspoint/reading_stats_sleep.bin`, 2 bytes: version (`1`), then the style
(`0` Off, `1` Full, `2` Cover + band). A missing or short file, another version
or an unknown style reads as Off. Style numbers are stored, so they are never
renumbered.
