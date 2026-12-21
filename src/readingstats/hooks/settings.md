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
| src/activities/settings/SettingsActivity.cpp | 254 | Reads the stored stats style when the screen opens. |
| src/activities/settings/SettingsActivity.cpp | 335 | Sleep Screen opens the popup with the upstream modes and the three stats options. |
| src/activities/settings/SettingsActivity.cpp | 718 | Sleep Screen shows the chosen stats option as its value. |
| src/activities/settings/SettingsActivity.cpp | 210 | Lists the Clock entry on every board, not only boards with a clock chip (IRS-16). |
| src/activities/settings/StatusBarSettingsActivity.cpp | 74 | Lists the clock entries on every board (IRS-16). |
| src/SettingsList.h | 331 | Keeps the Clock, Clock format, Timezone, DST and Clock in header rows on boards without a clock chip (IRS-16). |
| src/activities/settings/ClockSettingsActivity.h | 3 | Includes the Clock screen model for the note members and ClockDisplay for the text size (IRS-20). |
| src/activities/settings/ClockSettingsActivity.h | 15 | Seven rows in flag-on builds: Set Time and Set Date follow Sync clock now (IRS-20). |
| src/activities/settings/ClockSettingsActivity.h | 32 | The sync row's time buffer holds the longest clock text, `~12:00 PM` (`clockDisplay::TEXT_SIZE`). |
| src/activities/settings/ClockSettingsActivity.h | 39 | Holds the set result and the note line text, read on enter and when a set screen returns (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 17 | Includes ClockDisplay for the sync row, plus the Set Time / Set Date screen and its model (IRS-16, IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 34 | Adds the Set Time and Set Date row ids (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 44 | Adds the Set Time and Set Date row names (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 63 | Reads the note line when the screen opens (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 93 | Sync clock now refreshes the note line when it returns: a sync may finish a manual-time check (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 107 | Set Time and Set Date open the set screen; its result and the last check refresh the note line (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 145 | The sync row shows the time the clock shows (clockDisplay, manual offset applied), or Not Set (IRS-16, IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 157 | Draws the note line in a reserved band under the list (IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 181 | Refreshes the note line through `clockSet::formatNote`: the manual set result, else the last Wi-Fi check (IRS-20). |
| src/activities/settings/ClockSyncActivity.cpp | 17 | Includes the manual clock predicate and `clockSync::runWithoutChip` for the sync without a chip write (IRS-17, IRS-21). |
| src/activities/settings/ClockSyncActivity.cpp | 71 | Sends Sync clock now to `clockSync::runWithoutChip` (network time, dating, plugin drain, time from clockDisplay) when the board has no chip or `manualClock::chipSyncAllowed()` is false (a chip-board manual record waits for its check; chipRepair writes the chip) (IRS-17, IRS-18). |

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
