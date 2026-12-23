# Reading statistics

Fork-only feature of crossmx-reader. Upstream files reach it only through
hooks; see [hooks/README.md](hooks/README.md).

## Build flag

`CROSSMX_READING_STATS` switches the whole feature. `platformio.fork.ini` sets
it with `build_src_flags`, which reaches `src/` only, not `lib/`.

| Env | Flag |
| --- | --- |
| `default` (X4 and X3), `gh_release`, `gh_release_rc` | `1` |
| `x4pro`, `x4pro-gh_release`, `x4pro-gh_release_rc` | `1` |
| `default-rs-off`, `x4pro-rs-off` | `0` |
| every other board env | undefined (off) |

The release and RC envs have no flag-off twin; the two `-rs-off` envs cover
their boards. The `-rs-off` envs set their own `CROSSPOINT_VERSION`
(`<version>-dev-rs-off`), because `scripts/git_branch.py` adds the Git version
only for the upstream env names.

Flag-off build, used to prove the hooks change nothing:

```sh
pio run -e default-rs-off -e x4pro-rs-off
```

`platformio.local.ini` loads after `platformio.fork.ini`, so a personal
override of `build_src_flags` still wins.

## Boards

`env:default` builds one image for the X4 and the X3, so the X3 gets the
feature too. The X3 is untested: hardware tests cover the X4 and the X4 Pro
only.

What each board does with a sync:

- **Every board (X4, X3, X4 Pro):** the sync at sleep, the "Syncing device"
  page at wake with its book sync, and the manual sync.
- **X4 only:** the silent wake every 3 hours of sleep. It needs a confirmed X4
  with "Keep clock during sleep" on. The X3 and the X4 Pro never arm the timer.
- **Clock step:** the X4 asks for network time in every run. A board with a clock
  chip (X3, X4 Pro) asks only while its time is not set.
- **After the page at wake:** a confirmed X4 restarts and keeps the picture. The
  other boards open the book or Home directly.
- **Automatic Sync:** starts on for the X4 and off for the others.

**The X3 wake sync is untested.** Host tests cover its rules, but nobody has run
the page on an X3. The release notes say so too
([docs/fork-upstream.md](../../docs/fork-upstream.md#x3-note-in-the-release-notes)).

## State files

Every file the feature writes (logs, caches, snapshots) starts with a version
byte. A reader that finds an unknown version ignores the file and rebuilds it
or starts empty; it never parses an unknown layout. Bump the version whenever
the layout changes. The exceptions are the stats upload state, which keeps its
`counter_id` across versions (see [hooks/sync.md](hooks/sync.md)), and the clock
log, which has a version `v` in every line instead of a version byte.

All files are under `/.crosspoint/` on the SD card.

| File | Version constant | Version | If it is deleted or has another version |
| --- | --- | --- | --- |
| `reading_stats.bin` | `StatsCache::VERSION` (`StatsCache.h:57`) | 3 | Rebuilt from the session log on the next stats screen or sleep. Also rebuilt when the timezone rule changes. Version 2 stores that rule and counts streaks again when a held session is logged after newer ones. Version 3 keeps the layout and counts a book as finished from 98%; the next upload sends the books this changed again, under the same `counter_id`. |
| `reading_pages.bin` | `PageSidecar::VERSION` (`PageSidecar.h:20`) | 1 | Started over; older sessions show `--` for pages. |
| `reading_stats_sleep.bin` | `SleepStats::VERSION` (`SleepStats.h:20`) | 1 | The sleep-screen stats style goes back to Off: the upstream Sleep Screen mode shows. |
| `reading_stats_server.bin` | `StatsPull::VERSION` (`sync/StatsPull.h:81`) | 6 | The hub shows "Not synced yet" until the next sync. Version 3 adds the DEVICE_BOOKS records (the other devices' book rows); version 4 adds each row's title and author; version 5 adds the DEVICE_DAYS records (those books' reading per day, 1,016 bytes a device); version 6 adds the BOOK_TITLE records (titles from the server's progress list, 184 bytes a book). Until Sync, Finished Books and Book Stats show this device only. |
| `reading_stats_sync.bin` | `StatsSyncClient::Unsupported::VERSION` (`sync/StatsSyncClient.h:38`) | 1 | The "server does not support stats" marks are cleared. |
| `reading_stats_upload.bin` | `UploadState::VERSION` (`sync/UploadState.h:53`) | 1 | Another version keeps `counter_id` and resends. A too-short file turns the upload off. A deleted file makes a new `counter_id`, so the server counts this device twice: never delete it on a real account. |
| `reading_stats_upload_result.bin` | `UploadState::RESULT_VERSION` (`sync/UploadState.h:64`) | 1 | 12 bytes: this device's last stats upload result for the sync account. The upload still writes it, but no firmware code reads it since SV2-29. Nothing else is lost. |
| `reading_held_v1.bin` | `heldSessions::VERSION` (`held/HeldSessions.h:34`) | 1 | Sessions that ended before the clock was dated, held until a Wi-Fi sync dates them (IRS-7). The version is in the file name too, so firmware without it never opens the file. Another version is left untouched and no session is held or published until it is dealt with. Deleting the file loses the held sessions, which exist nowhere else. The stats screens add them at their estimated dates (`localStats::load`); uploads and `reading_stats.bin` never hold them. |
| `reading_steps.bin` | `stepLog::VERSION` (`time/StepLog.h`) | 1 | The corrections of past syncs, written only while the clock policy is on, kept until the held sessions they cover are dated. Those of this power-on are always kept, for a session still open in the reader. If deleted or another version: ignored and replaced at the next sync; held sessions it covered keep their own start (minutes off) or, when stamped before the first sync of an earlier power-on, are counted back. Max 32 corrections. |
| `sync_splash.run` | `MARKER_VERSION` (`power/SplashRun.cpp`) | 1 | Marks a "Syncing device" page that has not ended. It exists only while the page runs; only its presence counts. If one is left, the next wake opens without the page and removes it. |
| `sync_age.bin` | `syncAge::VERSION` (`power/SyncAge.h`) | 1 | 16 bytes: when the last complete sync or wake page was, in the time of the clock that runs through sleep ([hooks/sleep.md](hooks/sleep.md#syncing-device-page-at-wake-apc-13)). If deleted or another version: the age is unknown, so the 3-hour check passes at the next wake. |
| `sync_seen_v1.bin` | `seenRecords::VERSION` (`sync/SeenRecords.h`) | 1 | Per book, the last server progress record this device handled ([hooks/sync.md](hooks/sync.md#continue-from-another-device-apc-15)). If deleted or another version: started over; the next book sync then moves or asks once more per book when the server is further. At most 256 books, the oldest goes first. |
| `pending_position.bin` | `pendingPosition::VERSION` (`sync/PendingPosition.h`) | 1 | One book: a fetched remote position not yet applied or asked about, and the position before a move, written by the book sync ([hooks/sync.md](hooks/sync.md#continue-from-another-device-apc-15)) by the sync at sleep, and by the fetch of a wake with no screen ([hooks/sync.md](hooks/sync.md#book-step-without-a-screen-sv2-16)); the reader menu offers the position before the move as "Go back to 38%" ([hooks/reader.md](hooks/reader.md#go-back-sv2-9)). A damaged file or another version is removed. Then, or if it is deleted, the question is not asked until the next sync and Go back is not offered. |
| clock log, two files; see [power/drift-log.md](power/drift-log.md) | `driftLog::FORMAT` (`power/DriftLog.h`) | 1 | Only the history of clock drift and battery use is lost. Lines with another version are skipped. |

`reading_stats_server.bin`, `reading_stats_upload.bin`, `reading_held_v1.bin`, `reading_steps.bin`, `sync_seen_v1.bin` and `pending_position.bin` also have a `.bak`
copy while `Storage.replaceFile` swaps them, and the readers use it after a
power cut. `reading_sessions.jsonl` is upstream's session log, the source of
every figure. It has no fork version byte, and the feature never rewrites it.

## Time states

`timeState::now()` (`time/TimeState.h`) is the one place that says how far the time can be trusted.
There are four states.

| State | Meaning | Sessions | Upload `device_time` | Hour | Note | Manual set |
| --- | --- | --- | --- | --- | --- | --- |
| Trusted | The last sync is less than 6 hours old, or the clock chip holds a plausible date. | Stamped trusted and appended at once. | Raw `time()` while SNTP set the clock this power-on and the sync is fresh. | Shown. | None. | Refused while the sync is trusted; accepted when only the chip makes the time trusted. |
| Drifting | The clock kept running and the last sync is 6 hours old or more. | A new session is held until the next sync and dated by it, never published with its uncorrected start except after a battery cut. | Left out. | Shown with a `~` (this state needs the policy on). | "Estimated until Wi-Fi sync". | Accepted; the check waits for the next step. |
| Estimated | The clock was cut and runs from the saved time, or it was set by hand. | Held until a sync dates them. After a sync in the same power-on (policy on), a hand-set time does not move the start of a held session; the next sync dates it. | Left out. | Policy off: hidden, unless set by hand. Policy on: `--:--` after a cut (the date gets the `~`), a `~` when set by hand. | "Estimated until Wi-Fi sync". | Accepted. |
| Never synced | No floor and no sync. | Held. | Left out. | Hidden. | The never-synced note. | Accepted. |

With the policy off a manual time over a chip stays Trusted. [hooks/header.md](hooks/header.md) lists the hour and
date texts per state.

**The 6-hour rule** lives in `time/ClockPolicy.h`: `clockPolicy::syncTrusted()` is the one rule. When the clock
keeps running in sleep (`clockPolicy::keepsClock()`), a sync is trusted while the raw clock is less than
`TRUST_S` (6 hours) past the latest step, and not before it. When it does not, a sync is trusted for the whole
power-on, as before, and Drifting never occurs. Every reader asks `Snapshot::trustedAt(rawNow)` or `classify()`;
none keeps its own copy of the rule.

**Dating with many syncs.** With the policy on, a power-on can see many syncs, so a held session is dated by the
sync that came after it, not by the first one. Each sync saves its correction in `reading_steps.bin`
(`time/StepLog.h`). Sessions that share a correction get a part of it, by the time passed since the sync before.
Example: a sync finds the clock 36 min off, 12 h after the previous sync. A session that started 1 h after the
previous sync gets 36 min x 1 / 12 = 3 min. The first correction of a power-on counts whole.

- A session stamped before a sync is dated by that sync. With no sync since, it waits.
- After a battery cut and before a sync, a session keeps its own start (minutes off at most). The step of the
  later power-on is not used for it.
- When a correction was lost, a session stamped after a sync keeps its own start. One stamped before the first sync is
  dated as with the policy off.
- The stats screens use the same corrections (`localStats::load`).

With the policy off only the first step of a power-on counts, and the file is never read or written.

**The TimeSource record** (`time/TimeSource.h`) lives in RTC memory and holds the power-on span, the step
generation, the first step and `lastSync`, the network time of the latest step (set on every step). Its magic
is 0x3253524D ("MRS2"). A record with an older magic reads as no record, so the first boot after an update is a
new span; on a board with no chip date the time is estimated until the next sync. `timeSource::begin(clockLost)` also starts a new span when
the clock was lost. The queue of up to 8 unsaved corrections and the step that checks a hand-set clock are in their
own RTC blocks with their own magic words, so the span record and its magic stay the same.

**The setting.** "Keep clock during sleep" (`CrossPointSettings::keepClockInSleep`, JSON key `keepClockInSleep`)
turns the policy on. The policy, `clockPolicy::keepsClock()`, is the saved setting AND a confirmed X4
(`HalGPIO::isConfirmedX4()`). The setting is on by default, also when an older settings file has no key. An X3, an X4
whose detection was unclear, and every other board never get the policy, and their row is hidden on the device and on the
web settings page. The value is still saved on an X3, because one image serves both boards; it does nothing there. Images
without the X4 do not contain the setting.

- A timer wake asks the policy before the settings file is read. This is correct: only a sleep with the setting on arms
  the timer, the setting can only change while awake, and the default in memory is on.
- When the SD card fails at boot, the saved value is unknown. `src/main.cpp` turns the policy off for this power-on and
  saves nothing, so the sleep cuts the power.
- Setting off is the behavior from before the feature: the battery is cut at sleep, no timer wake, no silent sync, no log
  line, the hour is hidden after a sleep, no "~" and no "--:--". The "Syncing device" page does not depend on the setting: it then
  shows at every wake while Automatic Sync is on ([its rule](hooks/sleep.md#syncing-device-page-at-wake-apc-13)).
- Turning it off while sessions wait for a date: they are dated with the first sync of this power-on. When a sync has
  already set the clock, they are published with their own start, which can be some minutes off per hour since that sync.
  Until the next sleep cuts the power, a clock that ran through earlier sleeps still counts as trusted, so its hour shows
  without "~". On USB the power is not cut, as before the feature.

With the policy on an X4 above 20% keeps its clock through sleep, checks the battery every 3 hours and, with Automatic
Sync on, syncs over a saved network (see [hooks/sleep.md](hooks/sleep.md#sleep-with-the-clock-running-apc-10) and
[the silent sync](hooks/sleep.md#silent-sync-apc-11-sv2-20)), and a wake 3 hours or more after the last sync shows the
["Syncing device" page](hooks/sleep.md#syncing-device-page-at-wake-apc-13). The clock log is written
([power/drift-log.md](power/drift-log.md)). It also changes the trust rule, the clock texts and the dating of held
sessions. Details of the setting: [hooks/settings.md](hooks/settings.md#keep-clock-during-sleep-apc-12).

## Manual clock (IRS-18)

A board without trusted network time can have its clock set by hand (`manualClock::set`): no
sync this power-on or, with the policy on, a last sync 6 hours old or more. It keeps an offset
over `time()`: `time()` never moves and the trustedtime floor is never touched, so
`trustedNow()` and content protection do not change.

- **Where it lives.** In RTC memory (`timeSource::ManualRecord`) on the X4 and on a chip board
  whose chip has no reading; lost on a power loss. On a chip board whose chip has a reading it
  is stored in NVS (namespace `rsmanual`, key `rec`) relative to the chip, with the chip reading
  at the set. The generation counter is NVS `rsmanual`/`gen`.
  NVS record `rsmanual`/`rec`, 32 bytes little-endian (`NvsRecord`, `time/ManualClock.cpp`):
  u8 version (1), u8 phase (0 ACTIVE: the offset applies while it holds; 1 CHECKED: the check is
  done, the offset is never applied and the chip write is still due; an older record's padding
  byte reads as 0), 2 pad bytes, u32 span (the power-on span at the set), u32 stepGeneration (the
  `Snapshot::generation` at the set), u32 offsetGeneration (the id of this setting, from `gen`),
  i64 offset (manual UTC minus the chip reading at the set), i64 chipAtSet (the chip reading at
  the set). RTC record `timeSource::ManualRecord` (`time/TimeSource.h`), 24 bytes, no version
  byte: u32 magic (`MANUAL_MAGIC`, 0x4C4E414D, ASCII "MANL"; a missing magic means no record),
  u32 span, u32 stepGeneration, u32 offsetGeneration, i64 offset (manual UTC minus `time()` at the
  set). `begin()` clears it on a power-on or when the clock was lost, and it is void when the span
  or the step generation differs.
- **Check at network time (IRS-19).** The first step after a manual set checks it; a setting is
  never checked against a step that came before it. diff = network time minus the manual-based
  time (X4/RTC: the after of the step that follows the set, minus (its before + offset); chip board: time() minus (chip
  reading + offset)). An X4 setting made after an earlier sync (policy on) is compared with the step
  that follows it; it ends UNCHECKED with diff 0 only when that step is not known. |diff| <= 600 s
  (`manualClock::CHECK_TOLERANCE_S`): ACCEPTED, the manual dates stay. Over it: CORRECTED, the
  held manual starts move by diff. Either way the offset is dropped (network time rules) and
  sessions are appended and uploaded only after the check (`dating::dateAndPublish` entry form
  runs it first). While a chip-board manual record exists, stamps ignore the chip and use raw
  time, and the time state does not trust a chip whose write is still due.
  Persisted formats (old data stays readable): `rsmanual`/`rec` byte 1 (was padding) is now
  `phase`: 0 ACTIVE (every older record), 1 CHECKED (check done, offset never applied, chip
  write due). New key `rsmanual`/`res`, 24 bytes little-endian: u8 version (1), u8 outcome
  (0 PENDING, 1 ACCEPTED, 2 CORRECTED, 3 UNCHECKED), 2 pad bytes, u32 offset generation, i64
  diff, i64 at (network time of the check, 0 while PENDING). Written PENDING at a set;
  `manualClock::lastCheck` reads it for the Clock screen (IRS-20).
  Chip write order: mark the record CHECKED in NVS, then `chipRepair::poll` writes the chip
  (`HalClock::setUtc`, main task, on a new step generation, never while the check is pending),
  then drops the record. A power cut after the chip write leaves CHECKED: the offset is never
  applied twice and the next network time writes the chip again. clockHasBeenSynced is not
  touched.
- **When it is void.** A step or SNTP after a power loss no longer voids a record: it waits for
  the check. A chip read earlier than at the set stops the offset and the check reports
  UNCHECKED. Unchecked: a setting lost to a power loss on the X4 cannot be checked (decision
  manual-power-loss). Its sessions keep their manual dates and commit at the next network time;
  `manualClock::poll` stores UNCHECKED. Bad manual date: a manual start later than the network
  time of the step, the current span's first start, or a later span's manual start is ignored;
  the session is dated as if it had none (counted back from the latest sync).
- **Held sessions.** Pending check: the RTC record of the current span (X4), or the NVS record
  in phase ACTIVE (chip board; survives power losses). While pending, the reader flush holds
  every session (`sessionStamp::routeFor(..., checkPending)`), and dating publishes nothing
  until network time. Held records: `manualStart` != 0 with `manualGeneration` 0 now means a
  checked (final) manual start; the check rewrites the records of its setting this way in one
  pass, so a cut never moves a start twice.
- **Files.** Fork code only: no non-fork file is touched.

## Rollback

Turning the flag off removes the feature from the firmware. It does not undo
what was already sent: counters and snapshots on the sync server stay as they
are, and state files stay on the SD card. A later flag-on build reads them
again through the version byte rule above.

Going back to a fork build from before Statistics v2:

- `reading_stats.bin`: that build knows version 2, so it rebuilds the file from
  the session log and counts a book as finished only at 100% again. No session
  is lost. The next Statistics v2 build rebuilds it once more, from 98%.
- `reading_stats_server.bin`: that build knows version 3 and ignores version 6.
  It shows no figures of other readers until its next sync. The titles and the
  other readers' days come back with the first sync of a Statistics v2 build.
- `pending_position.bin`: that build does not know the file and leaves it on the
  card. A kept question is not asked and Go back is not offered there.

## String flash exception

`STR_RS_*` strings ship on every board, also when the flag is off: the i18n
generator keeps a key when its name appears anywhere under `src/` or `lib/`;
the generator drops a key used only under a disabled `#if`, but it reads
`build_flags` only, and the fork sets `CROSSMX_READING_STATS` in
`build_src_flags`, so a `#if` on the flag counts as unknown and keeps the key. This cost is accepted. The flag-off size check
allows it: the flag-off `firmware.bin` may be larger than upstream by the
recorded string bytes plus the recorded code growth plus 512 B. The figures
are in [hooks/i18n.md](hooks/i18n.md), and the rule is in
[docs/fork-upstream.md](../../docs/fork-upstream.md#size-check-rule).

## Known limitations

- **Other readers need a snapshot.** Rhythm, the sleep styles, Finished Books
  and Book Stats add each other device's cached snapshot to the local figures.
  A session-only reader (for example KOReader) sends no snapshot, so its time
  is not in the sums. A device whose first fetch failed is missing
  until the next Sync.
- **Finished books on the sleep page.** The Statistics sleep page counts the
  same books as the hub (`StatsMerge::countFinished`). With more than 32 books
  on the server, a cut list of devices or books, or too little memory, both
  count this reader's books only, and Finished Books and Book Stats show only its
  figures. When the account has another reader, each screen then says "Some
  reading on other readers is not shown" (`StatsMerge::othersLeftOut`). The
  shared id of readers without their own id does not count as another reader.
  A reader whose rows were never fetched is left out without this note, except
  in the Timeline.
- **"Untitled book".** A finished book shows this only when no title exists in the
  stats rows (this reader's or another reader's) or within the page cap of the
  progress lookup: 4 pages of 16 books, the ones read last. A lookup that was cut
  starts again at the next sync
  ([hooks/sync.md](hooks/sync.md#titles-from-the-progress-list-sv2-22)).
- **Per-device GETs on an older server.** The per-device GETs reuse the
  per-book status handling, and a 404 does not count toward the two-failures
  stop. A server without the per-device route therefore gets up to 8 wasted
  requests on every refresh.
- **Manual sync refreshes.** Sync Progress in a book also uploads and downloads
  the stats, before and after the book. It retries endpoints marked unsupported
  and pays the cost above. Its compare screen appears after the download.
- **Book Stats chart.** A book read over at most 14 calendar days gets Minutes
  per Day, a longer one Minutes per Week. Both keep, per day or week, the larger
  of the local and the cached account minutes, not their sum: the account's days
  hold this reader's own uploads. The other devices' cached days (DEVICE_DAYS) are not used here. A book
  only the server knows has no chart, and no book has one until the time is known.

Possible later work: a refresh entry point that sends only the GETs; dedicated
`StatsSyncClient` endpoint types for the per-device GETs; record which devices
came back not found or whose book rows failed; let `fillFullPage`
(`SleepStats.cpp`) take day figures directly, so the copied formatting in
`SleepStyleFull.h` can go.

Not measured on hardware yet: see [Measurements](#measurements), and real `/stats/books` page sizes.

## Hardware checklist

The final pull request into `crossmx-development` copies this list. Run it on the X4
(`default`) and the X4 Pro (`x4pro`). The X3 shares the `default` image but is
untested; it has a DS3231 clock chip. The X4 Pro has a clock chip (BM8563);
the X4 has none. On the X4 the day figures (Today, the 7-day average, the streak,
the charts, the heat map, Reading Rhythm, book dates and the sleep-screen stats)
follow the time state: after Wi-Fi has set the time they show as on the X4 Pro;
while the date is only estimated from the restored last-known time they show with
the note "Estimated until Wi-Fi sync"; a reader who never synced sees the
"first network or manual time" note instead of day figures, with the totals still
counted. Steps that need a sync account use a test account, never a real
one.

### Statistics v2 pass (SV2-1)

The owner ticks one box per board. "Step" is a step of [All steps](#all-steps), "clock step" one of
[Keep clock during sleep](#keep-clock-during-sleep); they have the details and the failure signs. Unless a line says
otherwise: Automatic Sync on, a saved network in range, a CrossPoint Sync test account, a second reader that has read,
and no plugin that connects at sleep (its events can join Wi-Fi whatever Automatic Sync says).

| Item | Do and expect | X4 | X4 Pro |
| --- | --- | --- | --- |
| Update | Flash over an older build that has statistics. The first load is slower. This reader's totals and streaks stay the same; Books Finished may go up (98% rule). Until the first sync the hub shows "Not synced yet" and this reader only. The X4 has Automatic Sync on, once: turn it off, restart, it stays off. The X4 Pro keeps its saved value. | [ ] | [ ] |
| Sleep sync, 30 s | Read in an EPUB and sleep; then sleep from Home. The sleep picture stays, the log shows `[SLP] Sync on sleep: clock=…`, and on a blocked network it ends after about 30 s (steps 11 and 17). | [ ] | [ ] |
| Wake splash, 3 h rule, 20 s | Wake less than 3 hours after a sync: no page. Wake after 3 hours or more: "Catching up", at most about 20 s, then the book or Home (clock steps 14 to 19 and 21). | [ ] | [ ] |
| Silent wake, 28 s | Leave it asleep past a timer wake. The panel does not change and the log shows `Silent sync: …` (clock steps 5 to 10). | [ ] | n/a |
| Manual sync from the hub | The sync icon syncs. Back cancels: the hub stays open and keeps the old Synced time (step 7). | [ ] | [ ] |
| Manual sync from the book | Sync Progress syncs. Back cancels: the book opens (step 11). | [ ] | [ ] |
| Smart Sync move | The wake page says "Moved from 38% to 44%". The reader menu offers "Go back to 38%" as its first row; it opens the old page. The row goes after 2 forward turns or when the book is closed, and stays over a sleep (clock step 22). | [ ] | [ ] |
| Ask Every Time on the splash | "You read further" comes last, after the sync. Answer Continue, Stay and Back, with buttons and, on the X4 Pro, by touch (clock steps 23 to 25). | [ ] | [ ] |
| Ask Every Time kept | Wake to Home, press power late in the sync, or let the sync at sleep find the position: no question then. It shows when the book opens, also without Wi-Fi, and once only (clock step 20). | [ ] | [ ] |
| Stock KOSync server | Set Server Type to KoSync. Sleep, wake page and Sync Progress sync the position. No statistics are sent. The "Reading statistics" line of the wake page can show at first, then goes. The hub says "This sync server does not support stats…" and its icon starts no sync. No other error shows. | [ ] | [ ] |
| No account | The hub shows local figures and its icon opens the sync settings. The X4 still gets the time at sleep and in a silent wake. The X4 Pro, once its clock is set, uses no Wi-Fi at sleep and shows no wake page. | [ ] | [ ] |
| Automatic Sync off | No Wi-Fi at sleep (`Automatic Sync is off` in the log), no page at wake and, on the X4, no join on the timer. The manual sync still works. | [ ] | [ ] |
| Sleep screens | Statistics, and the band of Cover + Statistics and Custom + Statistics: no text says "This Device" or "All Devices", in English and in Spanish. "Books Finished" is the number of the hub (step 10). | [ ] | [ ] |
| Finished Books titles | A book finished on another reader and never opened here shows its title and author after a sync, also later without Wi-Fi (step 9). | [ ] | [ ] |
| Hub, Timeline, Finished Books, Rhythm | Steps 4, 8, 9 and 18, in portrait and landscape. | [ ] | [ ] |

For the owner to confirm, accepted as built in SV2-27: the Timeline shows one week per page with two-letter day names;
it writes "4 h 27 min" where the hub writes "4h 27m"; sessions that wait for a date show only after a Wi-Fi sync.

### Measurements

Nobody has measured these on a device. Write the numbers down; the X4 (ESP32-C3) matters most. Use a `default` or
`x4pro` build with the serial log open.

| What | How | X4 | X4 Pro |
| --- | --- | --- | --- |
| Time to sleep | Statistics style, books finished on two readers, from an open EPUB. Time from the power press to the finished page, and compare with the build before Statistics v2: "Books Finished" now reads the book cache and the server cache once more. | | |
| Length of a sync | `[SYNC] Sync trigger T outcome N after N ms`. T is 0 sleep, 1 wake page, 2 silent wake, 3 manual. For 2 the time counts from the wake. | | |
| Lowest free heap | `Min Free` in the `[MEM]` line, printed every 10 s while awake. It counts from the last start. Read it after the hub, Finished Books, Book Stats opened from the Timeline, a manual sync with an untitled book, and a kept question. | | |
| Heap at sleep and in a silent wake | "Books Finished" needs up to about 13 KB for a short time, and the silent sync (X4 only) 32 KB and TLS. The device sleeps before the next `[MEM]` line, so this needs a diagnostic build. | | |
| Free stack after a full sync | No log line prints it: it needs a diagnostic build. | | |
| Long session log | About 2,000 sessions: the time to open the hub (more than about 2 s is a problem) and `RSTIME: N entries in M ms` of the Timeline. | | |
| Kept question | A long chapter: how long the old screen stays before the box. | | |

### All steps

1. **Home row.** Home > "Reading Statistics" ("Estadísticas de lectura"),
   after the Plugins or OPDS slot and before File Transfer, in every theme.
   Expected: Confirm or a tap opens the Reading Statistics hub. Failure signs: the
   row is missing, or opens another screen, or the rows below it move.
2. **Home paging.** In a list theme, press Down on the last row and Up on the
   first. Expected: rows that do not fit go to a second page; no row sits under
   the button hints; on the X4 Pro a tap on page 2 opens the row under the
   finger. Failure signs: a hidden row, a tap on the wrong row, a stuck
   selection.
3. **Cover Grid tab.** Cover Grid theme > the sixth tab, the Reading Stats
   icon, with and without the Plugins or OPDS slot. Expected: the same hub
   opens; tabs keep their order. Failure signs: five tabs, a tap one tab off,
   a blank or wrong icon.
4. **Statistics hub.** Expected, after a short "Loading": three boxes (today, 7-day
   avg, Current Streak), "Last 12 Weeks" with a column per week, the labels Mo, We,
   Fr and Su, short month names above and the legend Less to More, then
   "All time: <time>, N books" (finished books), and three rows on every board: Timeline
   ("Yesterday: <book>"), Finished Books ("N this year") and Reading Rhythm (the
   reader type). The figures are this reader's plus the other readers' from the last
   sync, and no text names a reader or a scope. Confirm on a row opens its
   screen (Timeline: step 18). With an estimated date: the note "Estimated until Wi-Fi sync",
   but not while a sync note and the note about other readers both show. With more than 32 books on the server and a
   second reader: "Some reading on other readers is not shown", also in Finished Books, in Book Stats and on the
   Statistics sleep page.
   Never synced time: "--" in the boxes and the never-synced note in place of the map;
   the all-time line stays. No sessions: "No reading sessions yet…". Without a sync account: the
   local figures and no sync note; after a rejected sign-in or with a KOSync server: that
   message above the map. With an account and no sync yet: "Not synced yet…"; after a failed sync:
   "Sync failed…". Both say "Press Sync": that is the sync icon of step 7. In landscape the map is on the left, the boxes and the rows
   on the right. Failure signs: overlapping text, a row under the button hints, a
   shortened Spanish label, today not in the last column.
5. **Reader counting.** Open a book, turn 20 pages forward and 2 back, wait,
   close it. Expected: today and the all-time line of the hub grow by
   the minutes read. Open and close a book within 10 s: no new session. Failure signs: back turns
   counted, fast taps counted twice, a session from a short open.
6. **Hub after reading.** Open the hub after step 5, then rebuild its cache (step 13).
   Expected: the boxes, the map's shade of today and the all-time line agree with
   what was read. Failure signs: today not updating, a wrong day shaded.
7. **Sync from the hub** (test account, another reader has read). The header corner shows a
   refresh icon with "Synced 14:18" beside it: the local time of the last successful sync,
   without a date, and nothing before the first one. On a 480 px screen Spanish shows the time alone, and
   only the Wi-Fi icon during a sync.
   Press Up on the first row: the icon turns inverted and the button hint reads "Sync". Down
   goes back to the first row, Up to the last one. Press Select on the icon, or tap it.
   Expected: the icon changes to a Wi-Fi icon with "Syncing…" and the Back hint reads "Cancel";
   then the hub shows again with the other reader's time added and the new time beside the
   icon. Start it again and press Back: within about 5 s (longer on a bad network) the hub is back, still
   open, with the time of the last sync that ended. Without a saved network: "Sync failed…"
   and the old time. Without an account the hint reads "CrossPoint Sync" and the icon opens those settings; after
   signing in, Back returns to the hub and the icon syncs. With no reading sessions, or with a KOSync
   server, no sync starts and the hub keeps its message. Failure signs: Back
   also leaves the hub, a white or half-drawn screen after the sync, a tap on the icon that does nothing,
   a shortened title, no selected row after Down.
8. **Reading Rhythm.** Expected: a reader
   type with a percentage, Time of Day rows and, last, a Day of Week chart: one
   page in portrait, two in landscape. No calendar or streak. With a
   test account where another device has read, sync from the hub first (step 7):
   the figures are this device's plus the other device's, not the larger of the
   two. Without a sync, or when the device list was cut, they are local only.
   Failure signs: an empty extra page, the wrong weekday in solid
   black, the larger figure instead of the sum.
9. **Finished Books and Book Stats.** Read a short book to 98 %. Expected: it
   heads the list, under a heading for its month with the number of books
   ("December 2026 · 3"). The header shows "N this year". Each row has the title and
   a line such as "Dec 21, 3 days, 2h 35m". Books without a date come last under
   "No date". While the date is estimated the list starts with "Estimated until
   Wi-Fi sync"; a reader who never synced sees the never-synced note, no
   headings and "N finished" in the header. In landscape the list and the header stay clear of the button hints.
   No text names a reader or a scope. Selecting the book opens Book Stats with
   the title, the author when the book is in Recent Books or the server knows
   it, a progress bar at
   100%, Started, Finished, Days to Finish, Reading Time, Sessions and Avg
   Session ("--" when unknown), and a "Minutes per Day" chart. A book read over
   more than 14 days shows "Minutes per Week" instead. Back returns to the list. Empty list: "No
   finished books yet. A book counts when you reach 98%." Failure signs: the
   book missing, "File open failed", Back leaving the stats.
   With a test account where another device read a finished book: sync
   from the hub (step 7), then open Finished Books. Expected: the book's
   time is this device's plus the other device's, not the larger of the two; Book Stats sessions are the sum. Read only on
   this device, then reopen Finished Books without Sync: the new minutes
   are added once. Failure signs: the larger figure shown, the new minutes
   counted twice or not at all.
   A finished book never opened on this device shows its title and author from
   the server, also when no other device sent statistics for it: Sync then takes
   the title from the server's progress list. "Untitled book" stays only when the
   server has no title or no such list, or the book is not among the 64 read last; if the lookup did not finish, Sync again.
   Failure sign: a 32-character code as the title.
10. **Stats on Sleep Screen.** Settings > Display > Sleep Screen lists the
    upstream modes, then Statistics, Custom + Statistics and Cover + Statistics.
    Choose Statistics, then sleep. Expected: today's reading, streak, averages
    and the current book. On the X4 Pro, a "Last 12 Weeks" heat map follows the
    book, with 4 shades by minutes per day: an outline for no reading, light
    under 15 min, medium for 15 to 44 min, black for 45 min or more. It is
    hidden while the time is never synced; an estimated date shows it with the
    estimate note under the stats. After a sync
    from the hub (step 7), all sleep styles show this device's figures plus the other
    devices'; without one, this device's only. The "Books Finished" box of Statistics
    shows the same number as the all-time line of the hub.
    Then Cover + Statistics: the book cover with a white
    band at the bottom (date, Today, streak, book percent). Then Custom +
    Statistics: the custom sleep image with the same band (no book percent
    without an open book). Try a book without a cover ("No cover for this
    book…"), no custom image ("No custom sleep image…"), no open book, and an
    upstream mode such as Dark (the upstream sleep screen again). The row shows
    the chosen option after leaving and reopening Settings. Then choose
    Statistics, open an image in the file browser and use "Set as sleep
    screen": the row shows Custom + Statistics and the next sleep shows that
    image with the band; repeat from Cover + Statistics. From Dark, "Set as
    sleep screen" gives Custom as upstream. Failure signs: a gray or missing
    band, ghosting, a double refresh, the upstream sleep screen when stats were
    chosen, the stats page or the cover instead of the picked image after "Set
    as sleep screen".
11. **Sync upload** (test account). Read, then sleep with sync on. Expected on
    the serial log: `[SYNC] Statistics up: outcome=N`, then with an EPUB open
    `[SYNC] Bookmarks and reading sessions done`, then `[SYNC] Statistics down:
    state=N`, and last `[SLP] Sync on sleep: clock=…`. Then run Sync Progress
    from the book menu after another device has read. Expected: the lines
    "Getting network time..." (always on the X4), "Syncing…", the book's own
    line and "Syncing…" again, then the result or the compare screen, and
    `[SYNC] Manual sync: outcome=0 …` on the serial log. The hub adds the
    other device's time.
    With Smart Sync and the server ahead, the book opens at the server's page
    instead. Repeat it and hold Back during each line: the book opens within
    about 5 s (longer on a bad network) and stays open, at the same page unless
    the last line showed after a Smart Sync move. The next sync sends the rest.
    Failure signs: Back ignored, Back also leaving the book, a page move that starts after Back, a radio error on the compare screen's
    upload, a
    hang on sleep sync or manual sync, a sleep sync much longer than 30 s, the same history counted twice on the
    server, stale hub figures after a manual sync. On the X4 with only
    an estimated date, the upload still sends today's figures for the
    estimated day; a reader who never synced sends anchor day 0 and no day
    of its own.
12. **Header clock and date** (Settings > clock in header on). Expected on
    Settings, a catalog (OPDS) screen and Home in each theme: time left, long
    date centered on the same baseline, battery right ("December 18, 2026"; in
    Spanish "18 de diciembre de 2026"; other languages in English). The Library
    list header shows the date too, between the time and the battery, when it
    fits. Turn the setting off: neither time nor date. Rotate through all four
    orientations. On the X4 the clock shows once Wi-Fi or a manual set gave
    the time since the device was last powered on. On battery the X4 is
    powered off in sleep, so after a wake the time is only the last-known one:
    the clock hides and the date shows that estimate alone, centered on the
    clock's baseline, until the next Wi-Fi sync or manual set. With USB power the X4
    stays in deep sleep and keeps the clock. Both stay hidden while the time is
    never synced; the status bar clock follows the clock. Failure signs: the
    date over the time, battery or title; a clock on the X4 before any time
    was given; the old hour after a battery sleep.
13. **State files.** Delete `/.crosspoint/reading_stats.bin` and open the
    hub. Expected: the same figures after a slower first load. Never delete
    `reading_stats_upload.bin` on a real account (see State files).
14. **Flag off.** Flash a `default-rs-off` or `x4pro-rs-off` build. Expected:
    no Reading Statistics row or tab, a one-page Home menu, no header date, the
    upstream sleep screen and sync, and the state files left as they are. Flash
    the flag-on build again: the stats are back.
15. **Clock screen on the X4** (no clock chip). Settings > Clock, with Wi-Fi
    off at the start. Expected: "Sync Clock Now" waits for network time, dates
    the held sessions and then shows the time. Set Time and Set Date each show
    "Clock set; dated N sessions" when N held sessions were dated, or "Clock set;
    sessions not dated yet" when none could be dated; when network time has
    already set the clock, "Network time already set the clock". After the next
    Wi-Fi sync the note shows "Clock checked by Wi-Fi; within 10 min" when the
    manual time was within 10 minutes of network time, or "Clock was off by
    <time>; corrected by Wi-Fi" when it was more than 10 minutes off, and the day
    figures lose "Estimated" once the sync has run. Failure signs: the sync hangs
    without network time, held sessions still undated after a successful sync,
    no check note after the Wi-Fi sync, or a clock-chip reading shown on the X4.
16. **Clock screen on the X4 Pro** (clock chip). Settings > Clock > "Sync Clock
    Now" with Wi-Fi in range. Expected: it shows the network time, and the chip
    keeps it after a restart. Still in this power-on, try Set Time: it shows
    "Network time already set the clock". Restart with Wi-Fi off, then Set
    Time about 1 hour off. Expected: the header clock and Today follow the
    manual time. Read a few pages: the session reaches the hub only after
    the next Wi-Fi sync. That sync shows the check note (see step 15) and puts
    the clock back on network time. Restart again: the chip shows the network
    time, not the manual time. Failure signs: the chip shows the manual time
    after the check, the chip written before the check note shows, a manual
    time left in place after a Wi-Fi sync, a session lost or counted twice.
17. **Redraw after Automatic Sync** (X4, test account). Choose a Statistics
    sleep style and turn Automatic Sync on. Restart, read a book without Wi-Fi
    time, then sleep with Wi-Fi in range. Expected: the stats page draws, the
    sync runs, then the page draws once more (a clean refresh and a page
    refresh) with the dated figures. With nothing held, with Quick Resume or an
    upstream sleep mode: no second drawing. Failure signs: a blank or white
    page, a redraw on every sleep, figures that still miss the session.
18. **Timeline.** Hub > Timeline.

    Content, after a short "Loading": the header "Timeline" with the week ("Dec 14 to Dec 20"), a line for
    that week such as "4 h 27 min, 6 days, 3 books", then one entry per day, newest first, with a dot on a
    vertical line: the day in bold with its total, and under it each book with "38% to 44%, 42 min". A short
    move shows two decimals ("44.10% to 44.40%"). A book read only on another reader shows the time alone. The
    day a book reached 98% has a "Finished" badge. A day without reading is one line, "No reading".

    Navigation: Down goes to the next book, then to the next page. Each week starts a new page, back to the
    oldest day with reading of the last 12 weeks. Hold Down or Up, or swipe, for a whole page. Select, or a tap
    on a book, opens its Book Stats, also for a book in progress; an unfinished book read only on another
    reader has no progress figure there. Back returns to the same book, and Back again to the hub. Change the
    screen orientation, then open Timeline again: the text stays clear of the button hints.

    Notes: with an estimated date, "Estimated until Wi-Fi sync". With sessions that wait for a date (read 6
    hours or more after the last sync, or after a power cut), "Sessions waiting for a date are not shown yet"
    and "--" on empty days they may belong to; after a Wi-Fi sync they appear. When data was left out, "Some
    reading up to <date> is not shown" or "Some reading on other readers is not shown", and "--" on a day that
    may miss reading. With no sessions at all, "No reading sessions yet…"; on a reader that never had a time,
    the never-synced note.

    With a long session log, note the load time in the serial log ("RSTIME: N entries in M ms"). Failure
    signs: a text over another, a book missing or listed twice, a page that Up and Down skip, "File open
    failed" from Select.

### Keep clock during sleep

The owner runs this list. It must pass on an X4 with a dev build (a `crossmx-dev-<hash>` prerelease) before any
stable release.

X4 only, with the setting on (see "The setting" above) unless a line says otherwise. How it works:
[hooks/sleep.md](hooks/sleep.md#sleep-with-the-clock-running-apc-10). Lines of the clock log:
[power/drift-log.md](power/drift-log.md). Flash used by strings: [hooks/i18n.md](hooks/i18n.md).

Host tests prove the rules: when the battery is cut, the timer, which boards keep the clock, the order
of the pin calls, that a timer wake skips the panel probe and starts no activity, book or session, which log lines are written, and that with the policy off the pin calls are those of
before (`test/reading_stats/wake_route`, `sleep_policy`, `clock_log`, `clock_policy`, `silent_sync`,
`test/test_sleep_paths.py`, `test/test_keep_clock_setting.py`). `silent_sync` proves when a silent sync is due, that a crash in one blocks
Wi-Fi and cannot loop, that the sync runs clock, statistics up, book and statistics down with no screen, starts nothing after 28 s
and does nothing with Automatic Sync off, that `clockSyncRun::run()` scans, stops on a stop request or the time limit, turns the
radio off before it saves the correction and leaves held sessions held, and that the stop is checked
within one poll in the scan, the join and the wait. `wake_splash` proves when the "Syncing device" page shows, the order
of its steps and their 20 s limit, that it dates the held sessions, what a power press and a crash leave behind, that a
wake to Home syncs the last book and keeps a question for it, how the page ends on each board, what it says for each
result, that it is drawn only at the end of a step, that the page and its question fit, and that with Automatic Sync off
it writes no file and starts no radio. `wake_sync` proves the book sync of that page: the order of its phases, the
shared limit, the stop and memory checks before each phase, that unsent data stays queued, and when the page moves to
another device's position, asks, keeps the question or does nothing, also as the book step of the shared process. It
also proves that a wake with no screen only fetches and keeps the position, with no renderer, framebuffer or book, and
that the next wake applies it without Wi-Fi. `pending_question` proves that a kept question is asked when its book opens,
without a request, and what both answers do. `seen_records` proves the file of handled records and
`credential_default` the start value of Sync Behavior.

`policy_off` covers the whole flow in one test with the setting off: sleep, wake, clock text, sessions and the clock
log. Its expected values are the output of the firmware from before the setting (commit
69c6f563), recorded by `policy_off/record_baseline.sh`; never record them again from newer code.
`test/test_crossmx_strings.py` proves that this is the only setting added since that commit. `policy_off` also proves that with the setting off the "Syncing device"
page follows Automatic Sync alone.

Only the device proves that the pins hold their level in sleep, that nothing dips, what the panel shows
and how much battery the sleep uses. Run the lines in this order.

Awake, with a saved network in range:

1. **Usage lines.** Expected: the two small lines under the Clock list ("Last sync", "Last sleep") match the clock log.
   With the setting off both are hidden.
2. **Real battery level.** Measure the cell with a multimeter near full, near half and near 3.74 V.
   Expected: the level read is within a few percent of the SDK curve (3.74 V is 20%), moves in steps
   smaller than 10%, and USB plugged in and unplugged is each seen correctly. Failure signs: a level of
   0% or 100% at mid charge, jumps between reads, USB seen as present after unplugging.
3. **Wi-Fi join.** Join a saved network from the Wi-Fi screen, run "Sync Clock Now", use Sync Progress in a
   book with Wi-Fi off, then sleep with Automatic Sync on. Expected: each path joins and gets the time, normally
   within 5 s. Failure signs: a hang, a network in range not joined, a time that arrives only after 5 s or
   more.
4. **Sync Progress screen.** Open a book and use Sync Progress with the server record ahead, behind and equal, each
   with Smart Sync and with Ask Every Time. Expected: the same prompts as before this feature. Failure signs: a wrong
   page or device name, the wrong option selected, a damaged screen, `Framebuffer restore failed` in the serial log.

Asleep above 20% battery:

5. **GPIO13 latch.** On battery above 20%, sleep, wait past one timer wake (3 hours), then wake with
   power. Repeat after several silent syncs, and with USB plugged in and unplugged during the sleep. Expected: the
   device wakes with the right time each time. Failure signs: a cold boot, "--:--", a reset at the wake.
6. **Panel on a timer wake.** Leave it asleep past a timer wake. Expected: the sleep picture does not change or
   fade. Hold power around a timer wake (the serial log shows the wake), so the timer wake becomes a normal boot: the
   first screen draws correctly. Do the same after a power press that was too short.
7. **Panel in a silent sync.** With a saved network in range and the serial log open, leave it asleep past a
   silent sync (first one 15 minutes after the sleep when the last sync is 3 hours old or more), with Automatic Sync on,
   a sync account whose server has statistics, an EPUB as the last open book and at least one reading session.
   Expected: the panel does not change, the log line `Silent sync: clock=.. up=.. book=.. down=..`
   shows 2 (done) for each step, the clock log gets a wake, a sync and a sleep line, and after a night there is no new
   session. Then turn Automatic Sync off: the timer wakes show no join and come 3 hours apart. Failure signs: a flash, a
   new picture, a session made at night, `No memory for the statistics`, up or down with 3 (skipped) although the server
   has statistics, a crash report.
8. **Power press in a silent sync.** Hold power while the log shows the join, and another time while it shows
   the requests. Expected: the sync stops (a connection that is being made can delay it by some seconds) and the book opens, drawn correctly, with the SD card readable; a press that is too short sleeps again.
   Failure signs: a blank panel, an SD card error, a press that is ignored while held.
9. **A night above 20%.** Expected: the clock shows "13:00" or "~13:00", not "--:--", and the log shows how
   much battery the night used.
10. **SD write at wake.** After a night, open the clock log (its files are named in
    [power/drift-log.md](power/drift-log.md)). Expected: one `wake` and one
    `sleep` line about every 3 hours, and all books and settings intact. Failure signs: missing or broken
    lines, an SD card error at the next boot.

Low battery:

11. **20% or less.** Expected: on battery the power is cut and the next start shows "--:--". On USB, unplugging
    cuts the power.
12. **Battery cut before Wi-Fi.** At 20% or less, off USB, wait for the timer wake. Expected: the power is cut
    and the log shows no join. On USB at the same level the sync runs.
13. **Clock texts.** Look at "13:00", "~13:00" and "--:--" in the header and in the reader status bar, with the 12-hour
    and the 24-hour clock. Expected: every text is complete. "--:--" may sit slightly higher in the header than digits
    do. Failure signs: cut text, or text over the battery, the title or the page progress.

The "Syncing device" page, with the title "Catching up". It needs Automatic Sync on, a saved network, and a last sync 3
hours ago or more, whatever the time shows. "Make a sync due" below means: delete `/.crosspoint/sync_age.bin`, or cut
the power (sleep at 20% or less off USB, or pull the battery). A complete sync at sleep starts the 3 hours again, so
delete the file with the card out, after the sleep. Then wake:

14. **"Syncing device" shows only when a sync is due.** Make a sync due and wake with a saved network in range.
    Expected: the page shows once and the clock is "13:00". Sleep and wake again: no page. Then make a sync due and wake
    with Automatic Sync off, with no saved network, and with 4% battery off USB: no page, and no Wi-Fi in the log. With
    the setting off: the page at every wake. With no sync account and "13:00": no page. On an X3 and an X4 Pro the page
    follows the same rule.
15. **Restart after "Syncing device".** Expected: the page changes to the book or Home with no loading popup and no white
    page in between. Buttons, free memory and the Bluetooth page turner then work as usual. On an X3 and an X4 Pro there is
    no restart: the book or Home opens directly, the light stays as it was, a button held at the end does nothing, and
    then open a long chapter of a large book whose cache was deleted, after several such wakes: no restart gave the Wi-Fi
    memory back. Failure signs: a chapter that does not build, missing images, a restart in the serial log, a page turn or
    a menu nobody asked for, an "insufficient heap" or out-of-memory line.
16. **"Syncing device" ends by itself.** Do it again with the network out of range, then with a network that has no
    internet. Expected: "Not synced" within about 20 s, with "No Wi-Fi. Opening your book." only when the network is out
    of range, then the book opens on the same page; no new page for 3 hours. On a board with a clock chip that has no
    time yet, and on an X4 without a kept clock: the page again at the next wake.
17. **Power during "Syncing device".** Hold power, once at the start and once while the book line has the filled square.
    Expected: the device sleeps, in the second case when that phase ends, and the next wake opens the book.
18. **Crash or battery pull during "Syncing device".** Reset the device, and in another run pull the battery, while the
    page shows, then start it. Expected: the book opens without the page and without Wi-Fi, and the device does not go
    back to sleep. Failure signs: the page again at that start, a crash screen, a loop.

Book sync on that page, with a sync account and, unless the line says otherwise, an EPUB open:

19. **Book sync at wake.** Read a few pages, sleep with no network in range, make a sync due, then wake with the network
    in range. Expected: the book opens on the same page, and the server has the position and the session with the right
    date.
20. **Home or another format.** Wake to Home. Expected: the last open EPUB is synced too; with Ask Every Time and a
    further position on the server, no question shows, and opening that book asks it before the first page, also
    without a network. "Continue at 44%" opens that page with "Go back to 38%" in the reader menu; "Stay at 38%" opens
    yours. Opening the book again asks nothing, and opening another book never asks. Repeat in landscape, and sleep on
    the question: the next wake opens the book on your page. Repeat with a power press late in the sync, and on an X4
    with a position that a silent sync fetched: the question shows when the book opens. With Smart Sync the book opens
    on the further page, with no question. With a long chapter, note how long the old screen stays before the box.
    Then the sync at sleep: read further on another device and sync it there, sleep in the book here with the network in
    range, and wake within 3 hours. Expected: no "Catching up" page; with Smart Sync the book opens on the further page,
    with Ask Every Time it asks first. Failure signs: a Wi-Fi join, the box a second time, Home
    after that sleep. In another run wake into a book that is not an EPUB. Expected: the clock and the statistics only.
21. **Book sync on a slow network.** On a slow or throttled network, make a sync due
    and wake. Expected: the page ends after about 20 s, the book opens on the same page, nothing is lost or half
    uploaded, and the next sync sends the rest. Failure signs: the page stays much longer than 20 s, a session or
    bookmark is missing or doubled on the server, the server's progress moved back.
22. **Smart Sync at wake.** With Smart Sync, sync the book on the X4 first, read further on another device and sync it
    there, then make a sync due and wake. Expected: "All caught up", "Moved from 38% to 44%" under the book, and the
    book opens on that page. Then delete `/.crosspoint/sync_seen_v1.bin`, go back to an earlier page and repeat: it
    moves again, without a question.
23. **Ask Every Time at wake.** The same with Ask Every Time. Expected: "You read further" with both positions and when
    you read last; "Continue at 44%" opens that page, "Stay at 38%" keeps yours, and with no answer until auto-sleep the
    next wake opens the book on your page.
24. **No repeat.** After a move or "Stay", cause the "Syncing device" page again with no new reading elsewhere.
    Expected: no move and no question, also after Go to % back.
25. **Button held into the question.** Hold Confirm during the sync until the question shows, then release. Expected:
    the question stays open. On an X4 Pro do the same with a finger on the screen. Then leave the question with the Home
    gesture and open the book. Expected: the reader asks again. Failure sign: no question.
26. **Power click late in the sync.** With the short power press set to sleep, click power late in a sync that moves the
    page, then try a long hold. Expected: the long hold sleeps.
27. **Memory in the book sync.** Keep the serial log open in a book sync with a long chapter and Sync Clippings on, and
    note the lowest free heap and the largest block ([Measurements](#measurements)). Failure signs: an "insufficient heap" line, a
    crash, a restart loop.
28. **Spanish.** Repeat a move and a question in Spanish. Expected: the lines and the question fit. Failure signs: cut
    text, ghost text from the line before.

The setting itself:

29. **Setting off.** Turn "Keep clock during sleep" off, then sleep on battery. Expected: the next sleep cuts the
    battery, and after the wake the hour is hidden. With the row on, the clock keeps running.
30. **Row on an X3.** Expected: the row is missing on an X3, in Settings > System > Clock and on the web settings page.
