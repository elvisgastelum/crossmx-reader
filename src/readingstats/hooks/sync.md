# Sync hooks

The shared sync process and the places that start a sync.

| File | Line | Why |
| --- | --- | --- |
| src/sync/SyncEngine.cpp | 13 | Includes the handled server records (APC-15). |
| src/sync/SyncEngine.cpp | 99 | `push()` stores each accepted upload as the handled server record of its book (APC-15) and ends its kept question. |
| src/sync/SyncEngine.cpp | 113 | Stores a server record whose page was taken over, or is already the local one, as handled (APC-15) and ends the question kept under its id. |
| src/sync/SyncEngine.cpp | 83 | Notes when the server gave no answer for the other match method, so the fetch of a wake with no screen does not drop the record it kept from there (SV2-16). |
| src/sync/SyncEngine.h | 34 | Declares the field for it (SV2-16). |
| src/sync/SyncOnSleep.cpp | 13 | Includes `wakeSync::keepForOpen` (SV2-33). |
| src/sync/SyncOnSleep.cpp | 125 | Keeps a further server position for the next open of the book, and reports a failure when it cannot be saved (SV2-33). |
| src/sync/WakeDecision.h | 3 | Declares `wakeSync::decide`, what the book sync does with the server's record (APC-15). |
| src/sync/WakeSync.h | 3 | Declares `wakeSync::run`, the book sync of the "Syncing device" page at wake (APC-14), and `wakeSync::bookStep`, the same sync as the book step of the shared process; also `wakeSync::fetchStep` and `wakeSync::applyKept`, for a wake with no screen (SV2-16). |
| src/sync/WakeSync.cpp | 1 | Implements `wakeSync::run` and `wakeSync::bookStep`: progress first, then `syncEngine::syncExtensions`, under one `SyncDeadline` when the run has a limit (APC-14). Also implements `wakeSync::fetchStep`, whose request a stop cuts (`StepLimit`), and `wakeSync::applyKept` (SV2-16). |
| src/activities/reader/KOReaderSyncActivity.cpp | 27 | Includes the manual sync and what its screen reads (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 92 | Stores the server record whose page the manual sync applied as handled (APC-15), and ends an older "Go back" (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 101 | While the run lasts the activity does not leave; `runManualSync()` does it at the end (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 161 | Runs the shared process with `performSync()` as its book step; a flag-off build calls `performSync()` as upstream (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 168 | The run, its book step, the status lines of the other steps and their screen with the Cancel hint (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 347 | After Back the page is not moved and nothing is uploaded (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 357 | Stores a server record that is already the local page as handled (APC-15). |
| src/activities/reader/KOReaderSyncActivity.cpp | 412 | Keeps the radio on for the last step of the run (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.cpp | 651 | Draws the line of the run instead of the state while it lasts (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.h | 12 | Includes the step types (SV2-17). |
| src/activities/reader/KOReaderSyncActivity.h | 88 | Declares the members of the run (SV2-17). |
| src/main.cpp | 59 | Includes the sleep activity and sleep-stats style for the redraw (IRS-15), the clock policy, the sleep and wake rules, the clock log and the silent sync (APC-10, APC-11), the wake splash (APC-13), the SNTP step record (IRS-6), the chip repair (IRS-17), the sync at sleep (SV2-14), the background dating (IRS-9), the dated-session plugin event (IRS-11) and the upload `device_time` source (IRS-25), the manual clock poll (IRS-18). |
| src/main.cpp | 487 | The count of sessions Sync On Sleep dated this sleep (IRS-15). |
| src/main.cpp | 495 | The sync at sleep also runs without an open book (SV2-14). |
| src/main.cpp | 509 | The sync at sleep is one call of `sleepSync::run` (SV2-14). It keeps how many held sessions were dated for the redraw (IRS-15). A flag-off build keeps the join and `syncEngine::syncOnSleep` of upstream. |
| src/main.cpp | 626 | Clears the dated-session count before Sync On Sleep (IRS-15). |
| src/main.cpp | 638 | After every loan of Sync On Sleep and the Wi-Fi teardown, redraws the stats sleep page once when dating moved sessions; never for Quick Resume or a mode without stats (IRS-15). |
| src/main.cpp | 836 | Policy on only: restores the clock floor before the clock chip is read, and learns whether the clock was lost (APC-10). |
| src/main.cpp | 854 | Policy off: restores the clock floor as upstream; policy on: already done (APC-10). Starts the power-on span and the SNTP step record at boot, after the floor restore: a power-on or a lost clock starts a new span, deep sleep keeps it (IRS-6); policy on: notes the wake for the clock log (APC-10); then loads the manual clock record with `manualClock::begin()` on this task, so the render task never opens NVS on first draw (IRS-18); registers the plugin event of a dated session (IRS-11) and the raw-time `device_time` source of the session upload (IRS-25). |
| src/main.cpp | 1376 | Main loop: dates the held sessions in the background when network time arrived on any connection (IRS-9), and delivers their plugin events while Wi-Fi is up, without toasts (IRS-11); writes network time to a clock chip that holds no plausible date, once per step generation, on the main task (IRS-17); removes a void chip-board manual offset from NVS, on the main task (IRS-18). |
| src/activities/network/WifiSelectionActivity.cpp | 19 | Includes the background dating request (IRS-9) and the manual clock check read by the first-join chip sync (IRS-18). |
| src/activities/network/WifiSelectionActivity.cpp | 544 | On the first join, skips the chip sync while `manualClock::chipSyncAllowed()` is false; `trustedtime::startSync` and `dating::requestBackground` still run, and `clockHasBeenSynced` is unchanged (IRS-18). |
| src/activities/network/WifiSelectionActivity.cpp | 559 | After a join, asks the main loop to date the held sessions; the screen itself never waits (IRS-9). |
| src/network/WifiJoin.cpp | 13 | Includes `networkTime` for the time request after a join (APC-4). |
| src/network/WifiJoin.cpp | 151 | After a join, asks for network time again through `networkTime::request()`, also when SNTP already runs; a flag-off build calls `trustedtime::startSync()` as upstream does (APC-4). |
| platformio.ini | 320 | Turns lwIP's random SNTP startup delay off in every C3 env, so a time request goes out at once. It is a core setting, so the C3 flag-off build has it too (APC-4). |

`syncExtensions` sends no statistics: the statistics steps of the shared process do it, for every trigger: sleep, the
"Syncing device" page, the silent wake and the manual sync. What a run does not send goes with the next one, and nothing
is lost, because a snapshot holds the whole history.

The uploader keeps its state in `/.crosspoint/reading_stats_upload.bin`
(`src/readingstats/sync/UploadState.h`): the per-device `counter_id` and the
fingerprints of the last acknowledged snapshots. The `counter_id` sits at the
same bytes in every version and is never made again: a file with another
version keeps it and only its acknowledgements start over, and a file too
short to hold it turns the upload off, because a new `counter_id` would make
the server count this device's history twice. This is the one exception to
the version rule in [../README.md](../README.md#state-files).

Tests that pin it:

- `test/reading_stats/upload/UploadTest.cpp`: `CounterIdIsMadeOnceAndKept`,
  `AnotherAccountResendsEverythingWithTheSameCounterId`,
  `StateTooShortForTheCounterIdSendsNothingAndKeepsTheFile`,
  `AnotherVersionKeepsTheCounterIdAndResends`,
  `DamagedRecordsKeepTheCounterIdAndResend` and
  `CounterIdThatCannotBeStoredIsNeverSent`.
- One test per trigger that a whole run leaves it alone: `SleepSyncTest` and
  `SplashSyncTest` (`ARunChangesNeitherTheDatedLogNorTheCounterId`),
  `SilentWakeSyncTest` (`WithNothingHeldTheDatedLogAndTheCounterIdAreNotRewritten`)
  and `ManualSyncTest` (`AWholeRunKeepsTheSessionLogAndTheCounterId`).

## Wi-Fi join helper (APC-4)

`wifiJoin::join()` (`src/network/WifiJoin.{h,cpp}`) is the one place that joins a saved
network without a screen. It tries at most two networks, 10 s each. It calls `options.stop`
and checks the total limit every 100 ms, in the scan (asynchronous) and in the join; a radio
start or stop between two checks can add to that.

- `joinWifiForSleep` in `src/main.cpp`, for the plugin events of a sleep, uses `SCAN_IF_SEVERAL`: one saved
  network is tried
  directly; with several, a scan finds those in range, and the last one used goes first, then the
  strongest. It keeps its own rules: the battery check (`sleepBatteryAllows`, no join below 20%),
  the popup, one failed join per sleep and `setSleep(false)`.
- The manual sync uses `LAST_THEN_OTHER`: no scan; the last one used, then the first other saved one.

`clockSyncRun::run()` (`src/readingstats/power/ClockSyncRun.h`) joins with `SCAN_ALWAYS`,
`limitMs` and `stop`; `syncProcess::run()` passes the last two as well. It joins with a scan, waits for a new SNTP step (`networkTime::waitForNewStep`
takes the same `stop` function and ends with `STOPPED`), and turns the radio off. Only the option
`keepRadio` changes this: after `SYNCED` the radio then stays on, and the caller must call
`radioOff()` (no caller uses it since SV2-24). After any other result the
radio is always off. Then it moves the queued correction to the SD card with `stepLog::save()`. It needs the SD card mounted
and starts no screen, session, dating, upload or plugin event. Since SV2-20 and SV2-24 no trigger calls it: the
silent wake ([sleep.md](sleep.md#silent-sync-apc-11-sv2-20)) and the "Syncing device" page
([sleep.md](sleep.md#syncing-device-page-at-wake-apc-13)) run the shared process.
The caller owns the radio: after any result but `JOINED` it must turn the radio off.

Every join asks for network time again with `wifiJoin::requestNetworkTime()`, also when SNTP
already runs from an earlier join in the same wake. The Wi-Fi screen keeps its own join, because
it runs from the activity loop, and calls the same function.

Host tests: `test/reading_stats/wifi_join/`.

## Shared sync process (SV2-3)

`syncProcess::run()` (`src/readingstats/sync/SyncProcess.{h,cpp}`) runs one sync in a fixed order: clock,
statistics up, book, statistics down. The sync at sleep, the manual sync (below), the silent wake
([sleep.md](sleep.md#silent-sync-apc-11-sv2-20)) and the
["Syncing device" page](sleep.md#syncing-device-page-at-wake-apc-13) run it.

Limit and Wi-Fi pick of each trigger:

- Sleep: 30 s, `SCAN_IF_SEVERAL`.
- Wake splash: 20 s, `SCAN_ALWAYS`.
- Silent wake: 28 s, `SCAN_ALWAYS`.
- Manual: no limit, `LAST_THEN_OTHER`.

Rules:

- No step starts after the limit or after a stop. A running step gets the time left and the stop function, and must
  end itself. Steps that were cut or not started are reported as unfinished, with the place where the next run can
  carry on.
- The process joins Wi-Fi at most once, dates the held sessions at most once (after the clock step, before anything is sent)
  and turns off a radio it turned on. A step does none of these.
- A step says what it needs. If the run cannot offer it, the step is skipped with a reason, which is not an error.
  Wi-Fi is different: without a network the step fails.
- The clock step runs in every run on a board without a clock chip, and on a chip board only while the time is not set.
- The Synced time of the hub (`StatsPull::Info::syncedAt`) changes only when the download ended OK and was not cut. A
  download that was cancelled or cut by the time limit keeps the old time, for every trigger. A cut during the title
  lookup after it keeps the new time: the statistics are complete then.

**Sync at sleep (SV2-14).** `sleepSync::run()` (`src/readingstats/sync/SleepSync.{h,cpp}`) is the one call from
`syncBookOnSleep` in `src/main.cpp`. It runs at every sleep with Automatic Sync on, also without an open book.

- No run, and no join, when Automatic Sync is off, the battery is below 20%, or a join of this sleep already failed.
  `main.cpp` also skips it while Bluetooth did not stop, and on a Picco on USB power.
- The book step is still `syncEngine::prepareSleepSync` and `syncOnSleep`: extensions first, then the position, which
  never moves the server back and never moves the page here. A further position of the server is kept for the next open
  of the book (`wakeSync::keepForOpen`, [below](#book-step-without-a-screen-sv2-16)), so a wake that is too early for the
  "Syncing device" page still moves or asks. When it cannot be saved the step fails, and the 3 hours do not restart.
  New is the time limit: 5 s for one request, and no request after the 30 s of the run.
- The plugin events of the sessions just dated go out after the last step, while Wi-Fi is up, with at most the time left
  of the run. So a plugin host that does not answer cannot cut the sync; without time left the events stay queued.
- Unfinished steps are in the report and in the log line `[SLP] Sync on sleep: clock=.. up=.. book=.. down=.. next=..`.
  Nothing more is saved for them: unsent data stays queued on the SD card and the next run starts from the clock again.
- Nothing is shown when a step fails: the sleep screen is already drawn.

Host tests: `test/reading_stats/sleep_sync/`, and the book step in `test/reading_stats/sync/`.

**Manual sync (SV2-17).** `manualSync::run()` (`src/readingstats/sync/ManualSync.{h,cpp}`) has two callers:
Sync Progress in the book (`KOReaderSyncActivity`) and `StatsNetSession::refresh`, without a book: the sync icon of the
statistics hub (SV2-25). Sync clock now in the settings only sets the clock and does not use it.

- No overall limit. Each request gets at most 5 s, also those of the book step.
- Back, or Home, cancels (`BackCancel.h`): the request under way is aborted and no other is sent. A DNS lookup, a TCP
  connect or a blocked upload ends first. What the server acknowledged stays acknowledged; the rest stays queued for the
  next sync of any trigger. A cancelled Sync Progress returns to the book, also after Home.
- Back is not read while the server's position is mapped to a page (hold it then) or while plugin events go out.
- No account: `Outcome::NO_ACCOUNT`, without Wi-Fi. The screen then points to the sync settings. The Automatic Sync
  setting is not asked.
- Sync Progress joins on the Wi-Fi screen before the run, so the run uses that connection and leaves it up for the
  upload the user may still choose. The hub lets the run join, and the radio is off afterwards. If the connection
  drops before the first request, the run joins again and turns the radio off at its end: Upload Local then shows a
  network error, and the user starts Sync Progress again.
- The book step is `KOReaderSyncActivity::performSync()`: pull, compare, and with Smart Sync the upload or the move.
  The compare screen and the other results appear after the last step, so a question never holds up the statistics. The
  book is closed for that step and loaded again for the compare screen.
- A page taken from the server ends an older "Go back" (`pendingPosition::moveUsed`).
- The plugin events of the sessions just dated go out after the last step, for at most 5 s (a blocked connect can take
  longer). After a cancel they stay queued.

Host tests: `test/reading_stats/manual_sync/`.

**Clock step.** `clockStep::make()` (`src/readingstats/sync/ClockStep.{h,cpp}`) makes the step and tells the run which
clock the board has. The step only waits for new network time; the join, the radio and the dating stay with the process.

- "Not set" on a chip board: `clockHasBeenSynced` is off, the chip holds no plausible date (it lost its
  power), or a manual setting marks the chip as wrong (`timeState::chipDate`).
- After new network time a chip board writes the chip and turns `clockHasBeenSynced` on, so later runs skip the step.
  When the chip write fails, the next run tries again. While a manual setting waits for its check, only `chipRepair`
  writes the chip.
- No answer in 10 s, the limit or a stop: unfinished. No network: failed.
- With Automatic Sync off an automatic trigger gets no clock step.

**Setting of a run.** `automaticSync::allowsWifi()` (`src/readingstats/sync/AutomaticSync.{h,cpp}`) loads the saved
Automatic Sync setting and answers for the whole run. A file that cannot be read counts as off; without a file (a new
install) the default of the board counts. `syncProcess::run()` does not ask: the caller asks first and starts no run
when the answer is no, or the other steps would still join Wi-Fi.

Host tests: `test/reading_stats/sync_process/` and `clock_step/`.

## Book sync at wake (APC-14)

The book step of the "Syncing device" page: `wakeSync::bookStep` over `wakeSync::run` (`src/sync/WakeSync.{h,cpp}`). It
syncs the last open book (`APP_STATE.openEpubPath`), also when the wake goes to Home. It needs a sync account and an EPUB
whose file is there; it does not need the network time. The page starts only with Automatic Sync on, so the step does not
read the setting again.

Order:

1. Phase 1, progress: GET the server position, compare it with ours, then PUT ours when it is
   further, or continue from the server's (APC-15, below). Our position comes from the saved
   `progress.bin`, not from a reader.
2. Phase 2, `syncEngine::syncExtensions`: clippings (only if Sync Clippings is on), the
   extensions probe, bookmarks and reading sessions (with the sessions that were just dated).

This is the opposite of `syncEngine::pull()`, which runs the extensions first and then the
progress. The order differs because this sync has a time limit: the progress goes first, so the
limit cannot cut it off. `pull()`, `syncOnSleep()` and the manual sync keep their
order; of these only the sync at sleep has a limit, the 30 s of its run. The wake sync calls the same steps as the others:
`syncEngine::syncExtensions` and `syncEngine::fetchProgress` of `pull()`, and `compareRemote` and `push`
of the manual sync.

Limit. All requests share the 20 s that began with the page, through `SyncDeadline` (see
[sync_request.md](sync_request.md)): at most 5 s for one request, and no new request after 20 s.
Unsent data stays queued, and the next sync sends it.

Guard. Before each phase, and again after each load of the book (before the GET and before the PUT), the run checks:

- Power pressed: stop.
- Time over: end.
- Less than 40000 bytes of free heap, or no free block of 20000 bytes: end.

A power press during a request is seen only after that phase ends, because a request cannot be
stopped in the middle.

The page is drawn only between the steps, because the framebuffer is lent while a request runs.

This step neither sends nor downloads statistics: the steps before and after it do.

The page is described in [sleep.md](sleep.md#syncing-device-page-at-wake-apc-13).

**Book step.** `wakeSync::bookStep` makes a `syncProcess::Step` of the same run, for every board. It needs Wi-Fi, the
renderer and the book. The caller keeps the `BookStep` and reads its `continuation` after `syncProcess::run()`, so a
question never holds up the steps that follow. `splashSync::run()` is its caller.

- `canAsk` off, for a wake to Home or a trigger without a screen: a question is not returned but kept (`KEPT`).
  `wakeSync::keepForLater()` does the same with a question that was returned but cannot be asked any more.
- Skipped: no sync account, or the book is not an EPUB.
- Failed: no document id, too little memory, a book or saved position that cannot be read, a failed progress request, a position or question that could not be
  saved, or failed clippings. Other reading data that was not sent only stays queued.
- Unfinished: the limit or a stop came before the step ended.
- A process run without a limit sets no `SyncDeadline`.

Host tests: `test/reading_stats/wake_sync`.

## Book step without a screen (SV2-16)

A silent wake cannot find the page of a server position: that needs the book, the renderer and the framebuffer. So the
work has two parts. `silentWakeSync::run()` runs the first at a timer wake; the "Syncing device" page and the reader call the second.

**Fetch.** `wakeSync::fetchStep` is the book step for that wake. It needs Wi-Fi and the path of the last open book. It
sends the same progress GET as the book sync (two with Smart Sync, one per match method), and keeps the record in the
pending-position file. It does not load the book: the document id comes from the file name or from raw bytes of the
file. It uploads nothing and syncs no clippings, bookmarks or reading data. The answer to the GET is collected on the
heap, so the step borrows no framebuffer, also on a C3.

- Not kept: a record that was handled before, or that is older than the handled or the kept one (server times, when both
  are known).
- An older kept record is removed when the server has none, answers 0%, or its record was handled before. A failed
  request leaves it. If only the request for the other match method fails, its kept record counts as that answer.
- With records under both match methods, the higher percentage is kept.
- After a change to another server, a kept record with a later time stays until a sync with a screen, or an answer of the
  user, ends it. The first apply can then still move to it; Go back undoes that.
- The caller must load `KOREADER_STORE` first. The limit and a stop also end a request under way, and the
  second request is then not sent (`StepLimit`). Each request has at most 5 s, but a DNS lookup or a connect can take
  longer.
- The step does not know whether the record is further than our page. A record behind it can be kept; the second part
  removes it.

**At sleep.** `wakeSync::keepForOpen` keeps the further record of the sync at sleep by the same rules. That sync asks only
under the configured match method, so a kept record of the other method stays when it is further.

**Apply.** `wakeSync::applyKept` decides later, at a user wake or when the book opens, without Wi-Fi, with the rules of the next section. It
has two callers: `splashSync::run()`, for a wake into the book when the book step did not end as done, and the reader at
every book open ([reader.md](reader.md#kept-question-at-book-open-sv2-28)). Smart
Sync moves and stores Go back, Ask Every Time returns the question (or leaves it kept with `canAsk` off), and a record
that is not further, was handled before or belongs to a book finished here is removed. Call it before the reader reads
`progress.bin`, and draw the whole screen afterwards: it borrows the framebuffer. The record stays for the next time if
the book or its saved page cannot be read, if there is no valid saved page, or if the pages cannot be compared.

## Continue from another device (APC-15)

`wakeSync::decide` (`src/sync/WakeDecision.h`) picks one action for the server's record. The page comparison is
`syncEngine::compareRemote`, the one of the manual sync.

- No record on the server: upload our page.
- The request failed, or the pages cannot be compared: keep the page, upload nothing.
- Our page is further: upload it.
- Same page: nothing is sent; the record counts as handled.
- The server is further, but the record was handled before, or the book is finished here: keep the page, upload nothing.
- The server is further with a record that was not handled here: Smart Sync moves, Ask Every Time asks. Smart Sync never
  asks. With no handled record at all the further page can be this device's own old upload; the old position is stored for Go back.

Sync Behavior is the only setting. It changes two things only: the move or the question above, and, as in the manual
sync, that Smart Sync also looks for a record under the other document match method.

**Move.** The server's page is written to `progress.bin` (`EpubReaderUtils::saveProgress`, as the manual sync does) and
the page says "Moved from 12% to 46%". The old position and both percentages go to the pending-position file
(`pendingPosition::recordMove`) for Go back; "Continue at 46%" does the same. The page is saved first, then the old
position, then the handled record. An older Go back of the book ends before that; if it cannot
be removed, the page stays and the next sync tries again. When only the old position cannot be stored, the move stays and there is no Go back. The reader menu
offers Go back ([reader.md](reader.md#go-back-sv2-9)).

**Kept question.** With `canAsk` off the server's position goes to the same file (`pendingPosition::keepRemote`) and the
record does not count as handled. A later sync removes it when the server is no longer further, when it moves the page,
or when the question is answered; a sync without an answer from the server leaves it. So do `syncEngine::push()` and
`rememberHandled()` (Sync On Sleep, the manual sync), but only for a record under the configured document id: a record
applied from the other match method leaves the question. Whoever asks a kept question must therefore first check that
`seenRecords::match` does not say `SAME`; `applyKept()` does.

**Question.** After the sync, with Wi-Fi off, the page shows both positions with "Continue at 44%" and "Stay at 38%"
(`ui/AskBox`). It takes input only after it is drawn and nothing was held for 150 ms, neither a button nor
a finger on the screen, so a press made during the sync does not answer it. Back is "Stay". So is no answer: the
question stays until auto-sleep, and `prepareForSleep()` then stores the record as handled. "Stay" uploads nothing, and
the next wake still opens the book. A power press during the sync opens the book without the question; a question that
was already found is kept, and the reader asks it when the book opens. So is a question that the Home gesture leaves
open.

**Handled records.** `/.crosspoint/sync_seen_v1.bin` (`readingstats/sync/SeenRecords.h`) holds, per book, the last server
record this device handled: server timestamp and position. These paths write it:

- `syncEngine::push()`, for each accepted upload: the wake sync, Sync On Sleep and the manual Sync Progress. The
  timestamp comes from the answer to the PUT. When either side has none, the position alone decides.
- `syncEngine::rememberHandled()`, when the manual sync applies the server's page or finds both sides equal, and in
  `wakeSync` after a move, an answer, or when both sides are equal.

A record found under the other match method is kept under its own document id, so an upload under the configured id
does not hide it.

A further record that Sync On Sleep kept, or that a manual sync left with Back only saw, is not stored as handled, so the
next open of the book, or the next "Syncing device" page, still moves or asks. A move saves the page first and the
record second: a power cut between them leaves both sides equal. The file is kept on every board and does not depend on "Keep clock during sleep".

**New and existing setups.** A new install has no `koreader.json`: it starts with Smart Sync, and the first save keeps it.
An existing file with no `syncBehavior`, or with an invalid one, loads as Ask Every Time, so no existing account starts
to move pages by itself. A saved choice is kept.

**Automatic Sync.** One setting for the sync at sleep, the wake page and the silent wake. It is the former Sync On
Sleep and keeps its key `syncOnSleep`. `syncProcess::settingAllowsWifi()` is its rule: off means no Wi-Fi for these
three, not even for the time of the X4. A new install starts with it on on an X4 and off on any other board. An existing
file is switched on once on a confirmed X4 and gets `"autoSyncSet": true`, so turning it off afterwards stays. Other
boards keep the saved value and never add the marker, but keep one they find. Older firmware ignores the marker and
drops it with its next save of these settings; after an update from there the X4 is switched on once more.

Host tests: `test/reading_stats/wake_sync`, `seen_records` and `credential_default`; that sleeping on the question
stores "Stay": `test/test_sleep_paths.py`.

## SNTP step record (IRS-6)

`src/readingstats/time/SntpStep.cpp` defines `sntp_sync_time()`, which replaces
the weak function of the pinned esp-idf (v5.5.5,
`components/lwip/apps/sntp/sntp.c:40-63`; `sntp_sync_time` is a weak symbol in the
prebuilt `liblwip.a`). lwIP calls it from its own task for every SNTP answer.
The override does what the default does in immediate mode: it sets the clock,
marks the sync `COMPLETED` and writes the time floor with `trustedtime::note()`,
because the registered sync callback is bypassed. It also records the step in
`src/readingstats/time/TimeSource.cpp`: the system time before and after, and a
generation counter that grows with every step. A flag-off build has no override
and links the weak default.

The record lives in `RTC_NOINIT` memory beside a magic word (0x3253524D, "MRS2"),
under a `portMUX` lock. The boot call (`timeSource::begin(clockLost)`, the second
hook above) clears it only when the magic word is missing, that is after a power
loss or when an older layout is found, or when the caller says the clock was lost;
deep sleep and a software restart keep it. The reset reason is never read. Only
the first step of a power-on is kept; a later step raises the generation and sets
`lastSync`, the network time of the latest step.

While the clock keeps running in sleep (`clockPolicy::keepsClock()`), every step is also queued as a correction, up
to 8, in its own RTC block with its own magic word ("SCP1"). The span record keeps its layout. The main task saves
the queue in `/.crosspoint/reading_steps.bin` (`src/readingstats/time/StepLog.{h,cpp}`): u8 version, u8 count, 2 zero
bytes, up to 32 records of 32 bytes, CRC-32. The save runs at the start of `dating::dateAndPublish`, so both sync
paths and the background pass reach it, and no non-fork file has a new hook. With the policy off nothing is queued
and the file is never read or written.

The span id names one power-on. `timeSource::begin()` bumps a counter in NVS
(namespace `rsspan`, key `span`) only when the magic word is missing, never
because `time()` looks implausible: on a never-synced X4 every deep-sleep wake
looks like a cold boot to `time()`, although the clock kept running. When NVS
cannot be opened the span id is a random word, so two power-ons still differ.

`timeState::now()` (`src/readingstats/time/TimeState.h`) is the only place later
stories read the time state: trusted (a sync less than 6 hours old, or a chip
with a plausible date), drifting (SNTP set the clock, the clock kept running and
the last sync is 6 hours old or more), estimated (the restored floor plus
uptime, or a manual time) or never synced, with the raw `time()` as the known
time (empty while never synced). The 6-hour rule applies only while
`clockPolicy::keepsClock()` is true; see `src/readingstats/README.md`. The host
stub `test/reading_stats/harness/TrustedTime.h` has `fake::now` (the floor),
`fake::rawTime`, `fake::syncResult`, `fake::lastSyncTimeoutMs` and the call
counters for tests of its readers.

The main task reads `{generation, first step}` with `timeSource::snapshot()` and
does its SD work only after it sees a new generation. The restore of the floor
in `trustedtime::init()` calls `settimeofday()` itself and is not a step.

## Held session store (IRS-7)

`src/readingstats/held/HeldSessions.{h,cpp}` keeps the sessions that ended while
the clock had no trusted date, in `/.crosspoint/reading_held_v1.bin`. It adds no
hook: nothing in a non-fork file calls it yet (the reader flush is a later
story). Each record carries what `ReaderActivity::flushReaderSession()` computes
from the live reader (both document ids, title, path, progress, seconds, end,
pages) plus the raw start, power-on span and step generation of
`timeSource`, a provisional manual start with its offset generation, and the
dated start once there is one.

- **Format.** A 5-byte header (`RSHD`, version), then records framed as u16
  length, payload, CRC-32. The version is also in the file name, so older or
  flag-off firmware never opens it. A file with our magic and another version
  byte is left byte for byte as it is and every call fails. A file with another
  magic is moved to `reading_held_v1.bad` and the store starts over.
- **Damage.** Reads step over a record that is not whole (bad CRC, or a length
  that is out of range or reaches past the end) to the next whole one, found by
  its length and CRC, so one bad length loses one record, not the rest. What
  follows the last whole record is cut off by the next `append` and dropped by
  the next rewrite; it holds nothing a CRC accepts.
- **Changing records.** `applyManualStarts` and `commit` copy the file to a temp
  file and move it over with `Storage.replaceFile`. Every record is old or new;
  after a cut between the two moves only the `.bak` exists and every call takes
  it back first. Nothing is replaced when no record changes.
- **Commit.** One call takes at most `MAX_BATCH` (32) records: one rewrite stores
  their dated starts, each record gets its `PageSidecar` line and then its log
  line (each only if it is not there yet, found by its start and, in the log, its
  document id), then one rewrite drops them. A record keeps the start it was
  first dated with; a retry never asks the dating callback again. The log is read
  once per batch with `SessionLogReader`, after its unfinished last line, if any,
  is ended with a newline so a line written whole but for the newline is found.
  When the log cannot be read to its end (`SessionLogReader::failed()`) the
  batch stops, because a second line would count the session twice. A record
  whose sidecar or log write fails stays held and the batch goes on with the
  rest. It is the only use of the
  sidecar and log for held sessions, so neither ever holds an undated session.
- **Memory.** One record at a time, on the heap (about 1.3 KB per call plus 1.3 KB
  for the batch); no vector. Run `commit` before TLS and the framebuffer loan.
- **Overlay.** `forEach` gives held sessions and their pages to
  readers at read time. They are never written into `StatsCache`.
- **Size.** The file has no cap. A reader that never connects to Wi-Fi holds one
  record (about 100 to 600 bytes) per session until it does.

Host tests: `test/reading_stats/held/` sweeps a power cut over every write,
truncate, create, remove and rename of a manual-offset pass and of a commit, with
and without a half-written last write.

## Dating before upload (IRS-9)

`syncProcess::run` gets network time, dates the held sessions and appends them once, after its clock step and before
anything is sent. A run without a clock step waits for the time itself, only when sessions are held. When
sessions are held and `networkTime::needed()` is true (no sync in this power-on or, with the policy on, the last one is
6 h old or more), `networkTime::waitForNewStep`
(`src/readingstats/time/NetworkTime.{h,cpp}`) restarts SNTP and waits up to 10 s
for the step generation (`timeSource`, RTC memory, read under its lock) to move. After
2.5 s without a step it asks once more: the restart can drop the answer to the request
the join just sent, and lwIP repeats a lost request only after 15 s.
When `needed()` is false it dates and appends at once, no wait and no SNTP restart. On timeout
the sessions stay held and are not in the session log, so the upload that follows
sends none of them; a later sync dates them.

- Notice lines of the manual sync: `STR_RS_CLOCK_GETTING_TIME` while the clock step runs, `STR_RS_CLOCK_TIME_TIMEOUT`
  when no time came. The sync at sleep shows none.
- Not inside `syncEngine::pull`: the process dates before the book step takes the loan.
- Background: `dating::pollBackground` in the main loop dates when a step arrived on any
  connection (the step generation changed since the last finished pass), and a Wi-Fi screen
  join calls `dating::requestBackground`. A pass dates one batch (`dating::BACKGROUND_PASSES`, 32 sessions) and
  the next loop pass carries on at once, so a backlog never blocks the loop for long. A failed pass retries after 30 s.
  A hand-set clock that waits for its check is not retried before a new step (`Result::needsStep`). A boot in an
  already trusted span dates once, because no generation is handled yet.
- Plugin events (IRS-11): `heldSessions::commit` calls the `dating::setPublished` hook once per
  session right after its log line (never for a line a cut call already wrote), which queues
  `reader.session` with the dated start and end (`sessionEvent::emitDated`, only when the binary
  document hash was stored, which needs a subscribed plugin or binary KOReader matching, and a
  plugin subscribes). One dating run (a sync-path call, or all the background passes of one backlog) queues at most
  `dating::MAX_ANNOUNCED_PER_CALL` events (6):
  the outbox drops everything past 4 KB. Sync On Sleep, the manual sync and the background pass then
  call `pluginevents::drain(nullptr, ...)` when they queued something and Wi-Fi is up: no
  toasts. A session that was
  never held keeps emitting at the reader flush. Ordering is the outbox's: emission order.
- Known limits: the wait blocks the loop task for up to 10 s, in the foreground paths only
  while the screen shows the notice; the background pass runs one batch on the loop
  task, with the SD card and no screen. Its plugin event drain can block the loop up to 15 s
  (`SLEEP_DRAIN_LIMITS`) inside whatever activity is open while Wi-Fi is up.

## Sync clock now and the chip repair (IRS-17)

- Sync clock now without a chip, or on a chip board while `manualClock::chipSyncAllowed()`
  is false (a chip-board manual record waits for its check; chipRepair writes the chip):
  `ClockSyncActivity::runSync` calls `clockSync::runWithoutChip`
  (`src/readingstats/ui/ClockSync.cpp`), because `halClock.syncFromNTP()` returns false without
  a chip. It calls `networkTime::waitForNewStep`: it restarts SNTP and waits up to 10 s for the
  next step, even when this power-on already has one, since the clock drifts across weeks of
  deep sleep. It asks once more after 2.5 s. Then it calls `dating::dateAndPublish()`, drains the plugin events it queued, and
  shows the time from `clockDisplay::formatTime`. A timeout shows the failure screen.
  `clockHasBeenSynced` stays as it is: it only gates the chip sync on the first Wi-Fi join.
- Chip repair: `chipRepair::poll()` (`src/readingstats/time/ChipRepair.{h,cpp}`) runs in
  the main loop after `dating::pollBackground`. Once per step generation, after SNTP set the
  clock and outside a step, it writes `time()` to the chip through `halClock.setUtc` when the
  chip holds no plausible date (`timeState::chipEpoch`). It runs on the main task only
  (HalClock has no lock and keeps a read cache), never in the SNTP override, and never calls
  `syncFromNTP` (no 5 s block, no SNTP restart). A chip with a plausible date is never touched.

## Dating entry (IRS-8)

`dating::dateAndPublish()` (`src/readingstats/dating/Dating.{h,cpp}`) is the one
entry that dates held sessions and publishes them: it reads the span, generation
and first SNTP step from `timeSource` (RTC memory, never RAM), then calls
`heldSessions::commit` until nothing dateable is left. When it returns, the
sidecar and the log hold every session that could be dated, and the caller
uploads. `dating::dateAndPublish(const Inputs&)` is the same with the inputs
given, for host tests. The syncs reach it through `syncProcess::run`
(IRS-9, above) and the reader flush holds sessions from IRS-10. `device_time` in the upload body is set by IRS-25 (hooks/reader.md, "device_time").

How a held session gets its start (`raw` is its stored system-clock start). These are the rules with the policy off;
the rules with the policy on follow.

- Generation above 0, any span: `raw`. It was stamped after a step, so it is
  network time already.
- Generation 0, current span: `raw + (after - before)` of this power-on's first
  step. This includes a session that began before the step and ended after it.
  With the policy off a second step changes nothing: only the first is kept.
- Generation 0, earlier span: counted back. The step of that power-on died with
  the RTC memory. Earlier spans, in span-id order, are laid end to end, the
  newest ending at the earlier of the step time and the current span's first
  session; inside a span the raw gaps are kept. A session starts at `end of its
  span - (latest raw end of the span - raw)`. Spans beyond 32 are folded into the
  oldest. A span that also holds sessions stamped after a step of its own
  power-on ends no later than the first of those, which are in network time.

With the policy on (`stepLog`), a session is dated by the step that followed it:

- Generation above 0 with a following step: `stepLog::correctedStart`, the correction of that step shared by the time
  passed since the step before it.
- Generation above 0 in the current span with no step since: it stays held until the next step. The pass still counts
  as done, so the background pass does not repeat it.
- Generation above 0 in an earlier span with no step since (the battery was cut first): `raw`, minutes off at most.
- Generation 0 in an earlier span whose first step was saved: that whole correction, not counted back.
- Generation 0, current span: `raw + (after - before)` of the first step, as with the policy off.
- A correction that is lost although its step came: `raw` for generation above 0; generation 0 is dated as with the
  policy off.

Starts are made unique by adding 1 s while one matches another start of the same
batch or one already in the sidecar. A record with a `manualStart` (a manual clock
setting, IRS-18) stays held at that start, and the overlay shows it there. After the
10-minute check (`dating::dateAndPublish`, `finalStart`) the start is final, moved by the
check's difference when it corrected the clock, and publishing uses it as the date unless
it is past its bound (`manualBound`: the step's network time, the first start of the
current span, or the manual start of a later span); a start past the bound is ignored and
the session is dated as if it had none. `dating::applyManual` writes `manualStart` through
`heldSessions::applyManualStarts`, using the same span counting as a step at the
manual time; `sessionStamp::flushSession` also writes it on a held append while an
offset is active. With no step in
this power-on (never synced, or the network time did not arrive) nothing is
dated, `Result::waiting` is set and the sessions stay held.

Counting back from the end of a span keeps a retry stable: the oldest sessions
are published first, and a span's placement depends only on newer spans, so a cut
between two batches never moves what is left (`ASpanSplitAcrossTwoBatches...`
pins it, with a cut at every mutation and a deep-sleep wake plus a second step
before the retry). Known limits:

- After a power loss the time the device sat off is not known, so an earlier
  span's dates are approximate (accepted in the epic).
- Span ids are read as growing. When NVS fails `timeSource` falls back to a random
  span id, and an NVS erase restarts the counter, so two spans may swap places or
  share an id: their dates are approximate.
- Uniqueness is checked against the sidecar and the same batch. A start dated by
  a different step that equals one still held, dated but not yet published, in a
  later batch is not seen.
- A held session is placed by its span, so the held file must list a span's
  sessions together, oldest first (the reader flush appends them as they end).
- More than 8 syncs while the card cannot be written (the queue is full), or more than 32 needed corrections, lose a
  correction; its sessions then keep their `raw` start.
- `PageSidecar::find` reads the whole sidecar, once per uniqueness probe.

### Statistics steps (SV2-7)

`statsSteps::up()` and `statsSteps::down()` (`src/readingstats/sync/StatsSteps.{h,cpp}`) are the two statistics steps.

- Up sends the probe with the newest book of the session log, then the new reading sessions and the changed snapshots.
  Down runs the GETs (`StatsPull::download`). It uses the probe answer of the up step, and sends
  the probe itself when the up step did not run or got no answer.
- No account, a stock KOSync server (its 404) and an empty session log make a step skipped, not failed.
  The 404 is only known with a network; the others are skipped without one, and need no Wi-Fi join.
  `statsSteps::lineHidden()` is true when both are skipped: the splash then hides the statistics line.
- The limit and the stop also end a request under way, but not a DNS lookup, a TCP connect or a blocked upload
  (`StepLimit.h`, through `SyncDeadline`). A step cut this way is unfinished and keeps what the server
  acknowledged.
- On the C3 a step needs the renderer, because the requests borrow the framebuffer. The framebuffer comes back white.
  Without a renderer the step is skipped (`NO_RENDERER`). The silent wake has none: it lends a heap block in place of the
  framebuffer and takes that need off the steps ([sleep.md](sleep.md#silent-sync-apc-11-sv2-20)).

Host test: `test/reading_stats/sync_process/StatsStepsTest.cpp`.

### Titles from the progress list (SV2-22)

After a download that ended OK, `progressTitles::fetch()` (`src/readingstats/sync/ProgressTitles.{h,cpp}`) looks for
the titles of finished books that would show as "Untitled book".

- The books are those Finished Books lists without a title from this device or from another reader's book rows. When
  there are none, or when the screens show local data only, no request is sent.
- It asks `GET /api/v1/progress` for pages of 16 items, newest progress first, at most 4 pages a run. It stops when
  every wanted book was listed, at the last page, or at the first answer it cannot use, such as the 404 of an older
  server. The result of the step does not change.
- A title found is stored in `reading_stats_server.bin` and later syncs keep it. Finished Books, Book Stats and the
  timeline show it offline.
- A book without a title on the server stays "Untitled book". The next sync asks again, up to the same 4 requests.

Host test: `test/reading_stats/progress_titles/ProgressTitlesTest.cpp`.
