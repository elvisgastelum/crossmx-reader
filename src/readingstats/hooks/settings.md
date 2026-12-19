# Settings hooks

Display > Sleep Screen lists the stats styles (RST-46). Flag-on builds list the
nine upstream Sleep Screen modes, then Statistics, Custom + Statistics and
Cover + Statistics. The shared settings list (`src/SettingsList.cpp`), the
settings file and the web settings page are not changed: they keep upstream
`sleepScreen` 0..8 only.

| File | Line | Why |
| --- | --- | --- |
| src/activities/settings/SettingsActivity.cpp | 44 | Includes the sleep-stats style and its option mapping. |
| src/activities/settings/SettingsActivity.cpp | 51 | Checks the mapping against SLEEP_SCREEN_MODE and holds the stored style for the row. |
| src/activities/settings/SettingsActivity.cpp | 251 | Reads the stored stats style when the screen opens. |
| src/activities/settings/SettingsActivity.cpp | 332 | Sleep Screen opens the popup with the upstream modes and the three stats options. |
| src/activities/settings/SettingsActivity.cpp | 713 | Sleep Screen shows the chosen stats option as its value. |
| src/activities/settings/SettingsActivity.cpp | 207 | Lists the Clock entry on every board, not only boards with a clock chip (IRS-16). |
| src/activities/settings/StatusBarSettingsActivity.cpp | 74 | Lists the clock entries on every board (IRS-16). |
| src/SettingsList.h | 326 | Keeps the Clock, Clock format, Timezone, DST and Clock in header rows on boards without a clock chip (IRS-16). |
| src/activities/settings/ClockSettingsActivity.cpp | 17 | Includes ClockDisplay for the time shown on the sync row (IRS-16). |
| src/activities/settings/ClockSettingsActivity.cpp | 104 | Without a clock chip the sync row shows the time the clock shows (clockDisplay), or Not Set while never synced (IRS-16). |
| src/activities/settings/ClockSyncActivity.cpp | 17 | Includes ClockDisplay, the dating entry and the plugin outbox for the no-chip sync (IRS-17). |
| src/activities/settings/ClockSyncActivity.cpp | 72 | Without a clock chip, Sync clock now restarts SNTP and waits for a new answer (up to 10 s) to set the system clock, dates the held sessions, delivers their plugin events and shows the time from clockDisplay; the chip-only syncFromNTP would always fail (IRS-17). |

## Clock rows without a chip

Boards without a clock chip keep the Clock settings entry, the Clock rows and
the clock position entry in the status bar settings (IRS-16), so local days
split at local midnight. The "clock has been synced" flag row stays chip-only.
Whether the clock shows is decided by `clockDisplay::shown()` (see
`header.md`).

## Mapping

`SleepStats::optionFor()` and `SleepStats::choiceFor()` in
`src/readingstats/SleepStats.h` map a list position to the stored pair
(upstream `sleepScreen`, stats style) and back:

- An upstream mode 0..8 stores that mode and style Off.
- Statistics stores style Full and keeps `sleepScreen`; Quick Resume or a
  transparent mode becomes Dark.
- Custom + Statistics stores Custom and style Custom + band.
- Cover + Statistics stores Cover and style Cover + band.

The mixed options store the matching upstream mode, so a flag-off build shows
that image. Quick Resume and the two transparent modes return before the sleep
hook, so with them the row shows the upstream mode, whatever style is stored.

The style is written first, and only when it changes. When that write fails,
neither setting changes. The web page writes `sleepScreen` without clearing
the stats style, as before RST-46. Choosing a custom image in the file browser
goes through the RST-49 hook (see `sleep.md`): from Statistics or Cover +
Statistics it gives Custom + Statistics; from any other mode it gives plain
Custom and clears a leftover stats style.
