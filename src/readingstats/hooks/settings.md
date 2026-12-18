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
| src/activities/settings/SettingsActivity.cpp | 246 | Reads the stored stats style when the screen opens. |
| src/activities/settings/SettingsActivity.cpp | 327 | Sleep Screen opens the popup with the upstream modes and the three stats options. |
| src/activities/settings/SettingsActivity.cpp | 708 | Sleep Screen shows the chosen stats option as its value. |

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
