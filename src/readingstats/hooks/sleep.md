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
| src/main.cpp | 570 | `sleepNow`: asks `clockSleep::plan()` how this sleep treats the clock, and puts a probed panel back to sleep when its power stays on (APC-10). |
| src/main.cpp | 581 | `sleepNow`: holds the pins and arms the timer the plan asks for, after the last use of the SD card (APC-10). |
| src/main.cpp | 706 | First in `setup()`: drives GPIO13 high before its sleep hold is released (APC-10). |
| src/main.cpp | 740 | A silent start (timer wake, or the restart after a crash in a silent wake) starts without the panel probe; any other start first releases the pins the sleep held (APC-10, APC-11). |
| src/main.cpp | 761 | A silent start checks the battery, may run the shared sync over a saved network, and sleeps again, or boots when power is pressed (APC-10, APC-11, SV2-20). |
| src/main.cpp | 796 | SD card failure at boot: the saved Keep clock during sleep value is unknown, so the policy is off for this power-on and nothing is saved (APC-12). |
| src/SilentRestart.h | 23 | Declares the silent restart that keeps the picture on the panel, for the end of the "Syncing device" page on an X4 (APC-13). |
| src/main.cpp | 232 | The silent restart to the book or Home without the loading popup (APC-13). |
| src/main.cpp | 984 | A "Syncing device" page that ended in a crash or a reset is not shown again, and the wake target opens instead of the crash screen (APC-13). |
| src/main.cpp | 1013 | After the silent-restart targets and before Home or the book, shows the "Syncing device" page when a sync is due (APC-13, SV2-18). |
| src/activities/util/BmpViewerActivity.cpp | 21 | Includes the sleep-stats style for "Set as sleep screen". |
| src/activities/util/BmpViewerActivity.cpp | 437 | "Set as sleep screen": Statistics or Cover + Statistics becomes Custom + Statistics before upstream sets Custom. |

## Sleep with the clock running (APC-10)

Only with the clock policy on (`time/ClockPolicy.h`): the Keep clock during
sleep setting is on and the board is a confirmed X4 (see "Keep clock during
sleep" in [settings.md](settings.md)). With it off every path below sleeps and
starts as before.

`sleepNow` in `src/main.cpp` is the one way into deep sleep: normal sleep, a
power press that was too short, a start by USB power, and a timer wake. It
calls `clockSleep::plan()`, which reads the battery, asks `power/SleepPolicy.h`,
writes the clock log, and saves the time with `trustedtime::note()` whenever the
battery will not hold the sleep. `HalPowerManager::prepareClockSleep()` then holds
the pins and arms the timer, right before `startDeepSleep()`.

- Policy off, an X3, an unclear detection, or 20% or less on battery: GPIO13, the
  battery latch, goes low and cuts the power, as before. No timer.
- X4 above 20%, or with an unknown level: GPIO13 is held high, the panel and SD
  pins are held, and a timer wakes the device after 3 hours.
- X4 on USB at 20% or less: the same, but GPIO13 goes low, so unplugging cuts the
  power.

Held pins: panel CS and SD CS high, so neither chip listens to the bus; DC low;
SCLK and MOSI high; panel RESET high (the SDK does that one). GPIO12 and GPIO13
are on the VDD3P3_CPU supply of the ESP32-C3, which stays on in deep sleep.

At a start, `restoreLatch()` sets the level and direction of GPIO13 while the
hold still freezes the pin, and only then releases it. It runs before
`BoardConfig::holdPowerRails()`, which releases first.

A timer wake (`HalGPIO::WakeupReason::Timer`) skips the panel probe, because the
probe resets the panel and ends its own sleep. `wakeRoute::probesPanel()` is the
one rule for that. It then sleeps again before any activity
starts. Only the clock log and, when a sync is due, the saved Wi-Fi
networks and the silent sync (next section) use the SD card or the radio. When
power is pressed at that moment, the start goes on as a power-button wake: the
pins are released, the panel is probed, and the usual hold check applies. A
click that starts and ends inside this short check is missed.

A rejected power press and a start by USB power have probed the panel. When its
power stays on, `sleepNow` starts the panel and sends it back to sleep, without a
refresh.

## Silent sync (APC-11, SV2-20)

A timer wake can run the shared sync over a saved Wi-Fi network. The wake stays
silent. `clockSleep::timerWakeBoots()` (`power/ClockSleep.cpp`) runs it, and
`power/SilentSync.h` holds the rules for when it is due and for a crash. With
the clock policy off none of it runs.

The order in one silent wake:

1. The crash marker is set. The battery is read before the radio starts, and
   the sleep that ends the wake uses that reading.
2. On battery at 20% or less the power is cut: no Wi-Fi, and the card is
   mounted only for the clock log. On USB the sync can run at any level.
3. If the sync is not due, no network is saved, or Automatic Sync is off, the
   radio stays off.
4. If it is due, the SD card is mounted to read the saved networks and the
   Automatic Sync setting. A setting file that cannot be read counts as off. The
   wake line of the clock log, with its own battery reading, is noted in memory.
5. `silentWakeSync::run()` (`sync/SilentWakeSync.{h,cpp}`) loads the settings (for
   the time zone) and the last open book, and runs the shared process
   ([sync.md](sync.md#shared-sync-process-sv2-3)): clock, statistics up, the
   position of the book, statistics down. The radio is off when it returns.
6. The wake, sync and sleep lines go to the clock log together, the marker is
   cleared, and the device sleeps.

The silent sync never draws the panel, loads the book, moves the page, or makes or
ends a session. Held sessions are dated and sent. Their plugin events are only
queued; the next drain delivers them. The position of the server is kept for
`wakeSync::applyKept()`, at a later user wake or when the book opens
([sync.md](sync.md#book-step-without-a-screen-sv2-16)).

A complete silent sync restarts the 3 hours of the "Syncing device" page. The page calls `applyKept()` only when its
own book step did not end as done; the reader calls it at every book open
([reader.md](reader.md#kept-question-at-book-open-sv2-28)).

With Automatic Sync off the timer still wakes the device every 3 hours for the
battery check, but the clock is not corrected.

Memory: the display is not started, so its 48 KB framebuffer does not exist. On the
C3 the statistics requests normally borrow it. Here `silentWakeSync::run()` allocates
32 KB (`SyncRequest::BUFFER_SIZE`) before the join, lends it through `buildscratch`,
and frees it before it returns, also when a power press goes on to a boot. If the
allocation fails, both statistics steps are skipped and the rest runs. The renderer
is passed only because the steps lock it; it is not started.

When it is due: 3 hours after the last silent attempt, whether it worked or not,
or 3 hours after the last successful sync from any screen. The newer of the two
counts. A wake up to 5 minutes early still counts as due, because the timer and
the clock can disagree a little. The first timer after falling asleep is at
least 15 minutes away, so a sync that is already due runs then.

Limits: no step starts later than 28 s after the wake, and a running request is cut
there. The rest of the 30 s is for the radio stop and the SD card. A DNS lookup, a TCP
connect or a blocked upload can take longer, and a radio driver call that never
returns has no hard stop.

Power press: the button is checked every 100 ms in the scan and in the join,
every 50 ms in the wait, and while a request waits for its answer. A press stops the sync. The start then goes on as a
power-button wake, and the hold is counted from the press. A click shorter than
one check can be missed. A DNS lookup, a TCP connect or a blocked upload does not
check the button, so a press in one is seen only if it is still held when that ends,
and the hold is counted from then.

Crash marker: it lives in RTC memory. Every timer wake sets it at its start and
clears it last, just before the sleep. A power press clears it too. After a
panic, watchdog, brownout, CPU lock-up or power glitch with the marker set, the
start is silent: no panel probe and no crash screen. `crash_report.txt` is still
written after a panic. There is no Wi-Fi until the next normal wake. The battery
check goes on every 3 hours. The restart after a crash does not set the marker
again, so a second crash is an ordinary one and cannot loop.
`silentSync::begin()` runs before `gpio.begin()`, so it decides from this record
and never asks the clock policy.

`wakeRoute::silentStart()` and `wakeRoute::probesPanel()` (`power/WakeRoute.h`)
own those start rules.

Host tests: `test/reading_stats/silent_sync` (`SilentWakeSyncTest` is the whole sync, compiled as for the C3),
`test/reading_stats/wake_route`.

## "Syncing device" page at wake (APC-13)

When the last sync is 3 hours old or more, a wake shows a short page, titled "Catching up", that syncs, and then the book or Home opens by
itself. There is no Skip button, but a power press ends the sync.

`power/SplashRule.h` decides, with the same rule for every board (SV2-18). The page is due only when every line is
true:

- The start is a power-button wake. A silent restart, a flash, a crash and a timer wake never show it.
- Automatic Sync is on (`automaticSync::allowsWifi()`). A settings file that cannot be read counts as off.
- The last sync is 3 hours ago or more (`splashRule::INTERVAL_S`), whatever the clock state. A board with a clock chip
  compares with the chip, an X4 that keeps its clock with the system clock. An X4 that does not keep its clock cannot
  know how long it slept, so every wake is due.
- With no sync account, only when the clock needs its time: the chip is not set, the X4 does not keep its clock, or it
  keeps it but had no network time since the power came on.
- A Wi-Fi network is saved.
- The battery has 5% or more, its level is unknown, or USB is plugged in (`sleepPolicy::wifiAllowed()`).

The saved networks and the battery are read only when the other lines are true.

`power/SyncAge.h` keeps the time of the last sync in `/.crosspoint/sync_age.bin`. Two things set it: a run of
`syncProcess::run()` of any trigger that leaves nothing for the next one, and the page, when it starts and again when its
sync ends (the sync can move the clock by months). A complete silent sync counts too. Without a clock
chip the time belongs to one power-on span, so the first wake after a battery cut is due.

The attempt counts, not its success (SV2-24):

- A page that failed, or that was skipped with the power button, also waits 3 hours. Otherwise a reader away from its
  network would wait at every wake. The sync at sleep does not wait, so the data can still go earlier.
- A board that cannot measure the 3 hours tries at every user wake: an X4 that does not keep its clock, and a clock chip
  without a plausible time. The chip gets its time from the first sync with network time, and then the 3 hours count.
  Until then a wake costs at most the 20 s, and nothing without a saved network or with Automatic Sync off.

The order, on every board:

1. `setup()` chooses the target, the book or Home, with the usual rule.
2. `splashRun::start()` writes the marker file `/.crosspoint/sync_splash.run` and restarts the 3 hours. When the file
   cannot be written, the page is skipped.
3. `SyncSplashActivity` draws the page in portrait: the logo, "Catching up", up to three lines and "Press power to skip".
   See [The page](#the-page-sv2-23).
4. When the power button is released, `splashSync::run()` (`sync/SplashSync.{h,cpp}`) runs the
   [shared process](sync.md#shared-sync-process-sv2-3) on the loop task: clock, statistics up, book, statistics down. One
   limit of 20 s counts from the start of the page; the network time gets at most 5 s of it. Held sessions are dated
   before anything is sent, at most 4 batches of 32; the main loop dates the rest later. Plugin events go after the last
   step, in the time left.
5. The book is the last open one (`APP_STATE.openEpubPath`), also when the wake goes to Home. Without an account, an
   EPUB or its file the step is skipped (`Result::bookLineHidden`). It can move the book to a further page of another
   device, or ask first; see [sync.md](sync.md#continue-from-another-device-apc-15). A wake to Home, and a run ended with
   the power button, do not ask: the question is kept in the pending-position file, and the reader asks it when the book
   opens ([reader.md](reader.md#kept-question-at-book-open-sv2-28)). After a power press on a wake into the book, that
   is right away. A question on the page shows after all steps, with Wi-Fi off, in an `AskBox`, and has no time limit of its own.
6. When the wake opens the book and the server could not be asked, `wakeSync::applyKept()` handles a position that the
   sync at sleep or an earlier wake kept: the book moves, or the question shows, without Wi-Fi.
7. The page is drawn once more with the result, the marker is removed, and the target opens. `splashSync::endOn()` says
   how. A confirmed X4 restarts with `silentRestartKeepingScreen()`: this gives the Wi-Fi memory back, and the picture
   stays until the target draws, with no loading popup. Every other board opens the target directly, once no button is
   held: a restart clears the X3 panel and cycles the power rails of a touch board. An X4 that was not detected for sure
   can be an X3 and opens directly too.

The page is an Activity, not a reader: it opens no session. The sync is started by the page, not by the book,
and the reader opens on the page that the sync saved.

Power press: it ends the sync within one check, 100 ms in the scan and join and 50 ms in the wait, and it aborts a
statistics request under way. During a book request the press is seen only after that phase ends, so the page can stay
up to the rest of the limit. No other step starts. The main loop then
handles the press as on any screen: a hold sleeps, and the book stays the target of the next wake, because
`prepareForSleep()` sets `lastSleepFromReader`. Any other press opens the target. A click that starts and ends before
the main loop runs again only ends the sync, also when a click means sleep.

### The page (SV2-23)

`ui/SyncSplashModel` holds the texts and marks, `ui/SyncSplashView` draws them, `ui/AskBox` is the question.

- Lines: "Clock", "Your place in <book>" and "Reading statistics". An empty square waits, a filled one is the current
  step, a tick is done. The statistics have two steps, before and after the book: their square is empty again while the
  book syncs. A failed step gets an empty square. A clock chip that holds the time gets a tick.
- The book line is hidden when there is no book to sync, the statistics line when `statsSteps::lineHidden()` says so.
- The page is drawn when it opens, when the next step starts after one that ended, and for the result, which stands for
  the end of the last step. Nothing is drawn when no mark or line changed, such as for a skipped step without a line, or
  for steps that fail one after the other without a network.
- After each drawing the font cache is freed: the requests need the heap.

The result:

- Every step done or skipped: "All caught up", footer "Opening your book".
- No network: "Not synced", footer "No Wi-Fi. Opening your book."
- A step failed or was cut by the limit: "Not synced", footer "Opening your book".
- After a move the book line adds "Moved from 38% to 44%" and has a tick, whatever the title says: a position that the
  sync at sleep or an earlier wake kept moves without a network. When "Continue" could not be saved, the error stands there instead and the
  title is "Not synced".

A wake to Home opens no book: its footer is empty, or "Wi-Fi not connected" (`STR_CLOCK_SYNC_NO_WIFI`). After a power
press nothing more is drawn, except a move.

The question: "You read further", with "Continue at 44%" and "Stay at 38%", or with two decimals when both round to the
same percent. Under the first stands when the other
position was saved: "Last read yesterday, 22:14", or the date for an older day and while the time is not known for sure.
Without a time from the server there is no such line. Back and a tap outside the box mean "Stay".

Crash marker: a file, not RTC memory, so it also survives a battery that is pulled or gives out. A start that finds it
removes it and opens the target without the page, the crash screen or Wi-Fi. `crash_report.txt` is still written. It
never sleeps again by itself, because only `silentSync` turns a crash into a silent start and a normal wake cleared it.

Limits: 20 s is not a hard bound. A Wi-Fi driver call cannot be stopped in the middle, and dating many held sessions
comes on top. The same holds for the book sync: a request is cut at 5 s or at the limit, but a DNS lookup, a TCP
connect or a blocked upload cannot be interrupted. Plugin events, sent after the last step in the time left, have the
same limit: a host that does not answer can hold the page, and a power press waits for it. Data that did not fit is sent at the
next sync.

Host tests: `test/reading_stats/wake_splash`, the book step in `test/reading_stats/wake_sync`, the order in
`test/test_sleep_paths.py`.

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
whole log, and sleep waits for it once. The Statistics page also counts the
finished books of every reader (`StatsMerge::countFinished`, SV2-29): it reads
the book cache and the server cache once more and needs up to about 13 KB of
heap for a short time. When memory is short, or a list is cut, it counts this reader's books
only, and a line under the boxes says so when there is another reader.
The time and the heap are not measured on a C3 yet
([Measurements](../README.md#measurements)). The band styles free the stats summary
(about 4.5 KB) before the image is decoded and keep only the band text (under
200 bytes) until the image is shown.

## Choice file

`/.crosspoint/reading_stats_sleep.bin`, 2 bytes: version (`1`), then the style
(`0` Off, `1` Full, `2` Cover + band, `3` Custom + band). A missing or short
file, another version or an unknown style reads as Off. Style numbers are
stored, so they are never renumbered. RST-46 appended `3` and kept version `1`:
the layout did not change, and an older build reads `3` as Off.
