# Sync request hooks

Stats transport member of `SyncRequest` (RST-14).

| File | Line | Why |
| --- | --- | --- |
| src/sync/SyncRequest.h | 39 | Declares `exchange()`, a GET or PUT that returns the HTTP status and parses a 200 with a caller filter, nesting limit and size cap. |
| src/sync/SyncRequest.cpp | 104 | Implements `exchange()` with the same headers as `transfer()`; `send`, `sendBody`, `transfer` and `parse` are unchanged. |
