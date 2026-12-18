# Sync hooks

Stats snapshot upload on sleep sync and manual sync (RST-26).

| File | Line | Why |
| --- | --- | --- |
| src/sync/SyncEngine.cpp | 13 | Includes the stats uploader. |
| src/sync/SyncEngine.cpp | 45 | Uploads the global and per-book stats snapshots after the reading sessions, once the extensions probe offered them. |

`syncOnSleep` (`src/sync/SyncOnSleep.cpp`) and the manual sync
(`KOReaderSyncActivity::performSync`) both call `syncEngine::pull`, which runs
`syncExtensions`, so both reach the second hook. On both paths the serial log
shows `[RSU] Stats upload after sessions: outcome=N` just before
`[SYNC] Bookmarks and reading sessions done`.

The uploader keeps its state in `/.crosspoint/reading_stats_upload.bin`
(`src/readingstats/sync/UploadState.h`): the per-device `counter_id` and the
fingerprints of the last acknowledged snapshots. The `counter_id` sits at the
same bytes in every version and is never made again: a file with another
version keeps it and only its acknowledgements start over, and a file too
short to hold it turns the upload off, because a new `counter_id` would make
the server count this device's history twice. This is the one exception to
the version rule in [../README.md](../README.md#state-files).
