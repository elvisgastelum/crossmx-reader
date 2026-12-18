# Icon hooks

| File | Line | Why |
| --- | --- | --- |
| src/components/icons/readingStatsIcon.h | 4 | Compiles the reading-stats icon bitmaps only in flag-on builds. |
| src/components/themes/BaseTheme.h | 151 | Adds the `UIIcon::ReadingStats` value. |
| src/components/themes/lyra/LyraTheme.cpp | 24 | Includes the reading-stats icon header for Lyra menu rows. |
| src/components/themes/lyra/LyraTheme.cpp | 65 | Maps `UIIcon::ReadingStats` to the 32 px Lyra menu icon. |
| src/components/UiAppHelpers.h | 16 | Includes the reading-stats icon header for list rows. |
| src/components/UiAppHelpers.h | 115 | Maps `UIIcon::ReadingStats` to the 32 px list icon. |
| src/components/UiAppHelpers.h | 148 | Maps `UIIcon::ReadingStats` to the 24 px list icon. |
