# Sync hooks

Stats snapshot upload on sleep sync and manual sync (RST-26); the manual sync
also downloads the stats (RST-44).

| File | Line | Why |
| --- | --- | --- |
| src/sync/SyncEngine.cpp | 13 | Includes the stats sync hook. |
| src/sync/SyncEngine.cpp | 45 | Uploads the global and per-book stats snapshots after the reading sessions, once the extensions probe offered them; a manual sync then also runs the stats Refresh. |
| src/activities/reader/KOReaderSyncActivity.cpp | 27 | Includes the manual sync marker. |
| src/activities/reader/KOReaderSyncActivity.cpp | 163 | Marks the manual sync's `syncEngine::pull`, so the hook also downloads the stats. |
| src/main.cpp | 62 | Includes the SNTP step record (IRS-6). |
| src/main.cpp | 828 | Starts the power-on span and the SNTP step record at boot, after the floor restore: a power-on starts a new span, deep sleep keeps it (IRS-6). |

`syncOnSleep` (`src/sync/SyncOnSleep.cpp`) and the manual sync
(`KOReaderSyncActivity::performSync`) both call `syncEngine::pull`, which runs
`syncExtensions`, so both reach the second hook. On both paths the serial log
shows `[RSU] Stats upload after sessions: outcome=N` just before
`[SYNC] Bookmarks and reading sessions done`.

Only the manual sync downloads the stats. `performSync` holds a
`StatsNetSession::ManualSyncScope` around its `pull`, and the hook
(`StatsNetSession::afterSessions`) runs `StatsPull::refresh` after the upload
only while that marker is held, on the same `SyncRequest` and, on the C3,
inside the same framebuffer loan. Sleep sync never holds it and stays
upload-only. The refresh repeats the extensions probe (one more GET) and then
finds nothing left to upload. The serial log then shows
`[RSN] Manual sync refresh: state=N` before
`[SYNC] Bookmarks and reading sessions done`; a sleep sync never shows it.

The uploader keeps its state in `/.crosspoint/reading_stats_upload.bin`
(`src/readingstats/sync/UploadState.h`): the per-device `counter_id` and the
fingerprints of the last acknowledged snapshots. The `counter_id` sits at the
same bytes in every version and is never made again: a file with another
version keeps it and only its acknowledgements start over, and a file too
short to hold it turns the upload off, because a new `counter_id` would make
the server count this device's history twice. This is the one exception to
the version rule in [../README.md](../README.md#state-files).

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

The record lives in `RTC_NOINIT` memory beside a magic word, under a `portMUX`
lock. The boot call (`timeSource::begin()`, the second hook above) clears it only
when the magic word is missing, that is after a power loss; deep sleep and a
software restart keep it. The reset reason is never read. Only the first step of
a power-on is kept; a later step only raises the generation.

The span id names one power-on. `timeSource::begin()` bumps a counter in NVS
(namespace `rsspan`, key `span`) only when the magic word is missing, never
because `time()` looks implausible: on a never-synced X4 every deep-sleep wake
looks like a cold boot to `time()`, although the clock kept running. When NVS
cannot be opened the span id is a random word, so two power-ons still differ.

`timeState::now()` (`src/readingstats/time/TimeState.h`) is the only place later
stories read the time state: trusted (SNTP since power-on, or a chip with a
plausible date), estimated (the restored floor plus uptime) or never synced,
with the raw `time()` as the known time (empty while never synced). The host
stub `test/reading_stats/harness/TrustedTime.h` has `fake::now` (the floor),
`fake::rawTime`, `fake::syncResult`, `fake::lastSyncTimeoutMs` and the call
counters for tests of its readers.

The main task reads `{generation, first step}` with `timeSource::snapshot()` and
does its SD work only after it sees a new generation. The restore of the floor
in `trustedtime::init()` calls `settimeofday()` itself and is not a step.
