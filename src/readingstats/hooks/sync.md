# Sync hooks

Stats snapshot upload on sleep sync and manual sync (RST-26); the manual sync
also downloads the stats (RST-44).

| File | Line | Why |
| --- | --- | --- |
| src/sync/SyncEngine.cpp | 13 | Includes the stats sync hook. |
| src/sync/SyncEngine.cpp | 45 | Uploads the global and per-book stats snapshots after the reading sessions, once the extensions probe offered them; a manual sync then also runs the stats Refresh. |
| src/activities/reader/KOReaderSyncActivity.cpp | 27 | Includes the manual sync marker. |
| src/activities/reader/KOReaderSyncActivity.cpp | 163 | Marks the manual sync's `syncEngine::pull`, so the hook also downloads the stats. |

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
