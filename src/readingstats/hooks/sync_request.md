# Sync request hooks

Stats transport member of `SyncRequest` (RST-14).

| File | Line | Why |
| --- | --- | --- |
| src/sync/SyncRequest.h | 40 | Declares `exchange()`, a GET or PUT that returns the HTTP status and parses a 200 with a caller filter, nesting limit and size cap. |
| src/sync/SyncRequest.cpp | 105 | Implements `exchange()` with the same headers as `transfer()`; `send`, `sendBody`, `transfer` and `parse` keep their behavior. |

`SyncDeadline` (lib/KOReaderSync/SyncDeadline.h) gives one sync a time limit. Each request gets 5 seconds, or the time left if that is less. After the total limit nothing is sent, and the request fails as a network error, so unsent data stays queued. The limit is not exact on a bad network: a DNS lookup, a TCP connect or a blocked upload cannot be interrupted, so the last request may end after it. `send`, `sendBody` and `exchange`, and `getProgress` and `updateProgress` in `KOReaderSyncClient`, read the active deadline. It is not behind the flag because `lib/` does not get the flag, and without a deadline nothing changes. The wake sync (`src/sync/WakeSync.cpp`, APC-14) sets the 20 s of the "Syncing device" page. The steps of the shared process set the time left of their run, 30 s at sleep. The manual sync has no total limit, but its requests get the 5 seconds each, and Back ends them.
