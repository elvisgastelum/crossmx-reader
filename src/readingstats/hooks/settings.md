# Settings hooks

Display > Sleep Screen lists the stats styles (RST-46). Flag-on builds list the
nine upstream Sleep Screen modes, then Statistics, Custom + Statistics and
Cover + Statistics. For the sleep styles, the shared
settings list (`src/SettingsList.cpp`), the settings file and the web settings
page are not changed: they keep upstream `sleepScreen` 0..8 only. The one
addition to them is the Keep clock during sleep toggle (APC-12, see below).
Automatic Sync (SV2-5, SV2-6, see below) is an upstream row with a new label.

| File | Line | Why |
| --- | --- | --- |
| src/activities/settings/SettingsActivity.cpp | 44 | Includes the sleep-stats style and its option mapping. |
| src/activities/settings/SettingsActivity.cpp | 51 | Checks the mapping against SLEEP_SCREEN_MODE and holds the stored style for the row. |
| src/activities/settings/SettingsActivity.cpp | 254 | Reads the stored stats style when the screen opens. |
| src/activities/settings/SettingsActivity.cpp | 335 | Sleep Screen opens the popup with the upstream modes and the three stats options. |
| src/activities/settings/SettingsActivity.cpp | 718 | Sleep Screen shows the chosen stats option as its value. |
| src/activities/settings/SettingsActivity.cpp | 210 | Lists the Clock entry on every board, not only boards with a clock chip (IRS-16). |
| src/activities/settings/StatusBarSettingsActivity.cpp | 74 | Lists the clock entries on every board (IRS-16). |
| src/SettingsList.h | 27 | Includes the clock policy for the hidden-row rule (APC-12). |
| src/SettingsList.h | 335 | Keeps the Clock, Clock format, Timezone, DST and Clock in header rows on boards without a clock chip (IRS-16). On the X4 it hides the Keep clock during sleep row on every board the clock policy does not offer it to: an X3, an unclear X4 detection (APC-12). |
| src/SettingsList.cpp | 401 | X4: adds the Keep clock during sleep toggle, saved as `keepClockInSleep`, to the shared list, so the web page shows it too (APC-12). |
| src/CrossPointSettings.h | 293 | X4: the saved value `keepClockInSleep`, on by default (APC-12). |
| src/activities/settings/ClockSettingsActivity.h | 3 | Includes the Clock screen model for the note members and ClockDisplay for the text size (IRS-20). |
| src/activities/settings/ClockSettingsActivity.h | 15 | Eight rows on the X4: Keep clock during sleep follows Set Time and Set Date (APC-12). |
| src/activities/settings/ClockSettingsActivity.h | 17 | Seven rows on other boards in flag-on builds: Set Time and Set Date follow Sync clock now (IRS-20). |
| src/activities/settings/ClockSettingsActivity.h | 26 | On the X4 the list is one row shorter when the setting is not offered on this board (APC-12). |
| src/activities/settings/ClockSettingsActivity.h | 38 | The sync row's time buffer holds the longest clock text, `~12:00 PM` (`clockDisplay::TEXT_SIZE`). |
| src/activities/settings/ClockSettingsActivity.h | 45 | Holds the set result and the note line text, read on enter and when a set screen returns (IRS-20). |
| src/activities/settings/ClockSettingsActivity.h | 52 | X4: holds the clock log summary, its text and whether the row is offered; `loadUsage()` fills the summary (APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 17 | Includes ClockDisplay for the sync row, plus the Set Time / Set Date screen and its model (IRS-16, IRS-20). |
| src/activities/settings/ClockSettingsActivity.cpp | 40 | Adds the Set Time and Set Date row ids, and on the X4 the Keep clock during sleep id (IRS-20, APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 53 | Adds the Set Time and Set Date row names, and on the X4 the Keep clock during sleep name (IRS-20, APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 75 | Reads the note line when the screen opens (IRS-20). On the X4 it also asks whether the setting is offered and reads the usage lines (APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 109 | Sync clock now refreshes the note line when it returns: a sync may finish a manual-time check (IRS-20). On the X4 it also reads the usage lines again (APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 126 | Set Time and Set Date open the set screen; its result and the last check refresh the note line (IRS-20). On the X4 the Keep clock during sleep row flips the saved setting and reads the usage lines again (APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 170 | The sync row shows the time the clock shows (clockDisplay, manual offset applied), or Not Set (IRS-16, IRS-20). On the X4 the Keep clock during sleep row shows its checkbox (APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 185 | Draws the note line in a reserved band under the list (IRS-20). On the X4 it also draws the usage lines, above the note (APC-12). |
| src/activities/settings/ClockSettingsActivity.cpp | 225 | Refreshes the note line through `clockSet::formatNote`: the manual set result, else the last Wi-Fi check (IRS-20). On the X4 `loadUsage()` reads the clock log summary, only when the setting is offered and on (APC-12). |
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

## Automatic Sync (SV2-5, SV2-6)

The upstream row Sync On Sleep, in the CrossPoint Sync settings and on the web
settings page. It has no hook: only the text of the upstream key
`STR_SYNC_ON_SLEEP` and the default in
`lib/KOReaderSync/KOReaderCredentialStore.cpp` changed, so a flag-off build has
both. The value is still `syncOnSleep` in `koreader.json`.

It decides for the sync at sleep, the "Syncing device" page and the silent wake.
Off means that none of them uses Wi-Fi. The manual sync does not ask it.

A new install starts with it on on a confirmed X4, off on other boards. An older
file is switched on once on a confirmed X4; the marker `autoSyncSet` records it.
The rules are in [sync.md](sync.md#continue-from-another-device-apc-15),
"Automatic Sync". Test: `test/reading_stats/credential_default/`.

## Keep clock during sleep (APC-12)

Where it shows: the last row of Settings > System > Clock, and a toggle on the
web settings page. Only a confirmed X4 shows it. On an X3, an X4 whose
detection was unclear, and every other board, the row is hidden on the device
and on the web page, and the policy is off.

Default and upgrade: on. `CrossPointSettings::keepClockInSleep` is `1` in
memory, so a settings file without the key (an older file) also gives on. The
JSON key is `keepClockInSleep` in the upstream settings file. One image serves
the X3 and the X4, so the value is saved on an X3 too; it does nothing there.
Images without the X4 do not contain the setting.

Policy: `clockPolicy::keepsClock()` is true when the setting is on and the
board is a confirmed X4 (`HalGPIO::isConfirmedX4()`). A timer wake asks it
before the settings file is read. This is correct: only a sleep with the
setting on arms the timer, the setting can only change while awake, and the
default in memory is on.

Usage lines: under the list, two small lines from `clockLog::summary()`:
"Last sync: ..." (with "off by ..." when the sync has drift data) and "Last
sleep: ...% battery (...% per hour)". The summary reads the two log files, then
the lines waiting in RTC memory, then the syncs that have no line yet. A line
without data is not drawn: after a battery cut there is no battery line, and a
sync made while the setting was off has no "off by". With the setting off both are hidden. The log is
read when the screen opens, after the toggle, and when a sync returns. "Last
sleep" is the sleep since the last wake, so a wake every 3 hours splits a long
night into parts.

Turning it off with sessions waiting for a date: they are dated with the first
sync of this power-on. When a sync has already set the clock, they are
published with their own start, which can be some minutes off per hour since
that sync. Until the next sleep cuts the power, a clock that ran through
earlier sleeps still counts as trusted, so its hour shows without "~". On USB
the power is not cut, as before the feature.

SD failure: when the SD card fails at boot, the saved value is unknown.
`src/main.cpp` then sets the policy off for this power-on and saves nothing, so
the sleep cuts the power, as with the setting off.
