# Reading-stats server fixtures

Response bodies for the host tests. They are written by hand from the
crosspoint-sync API document, never captured by an agent from a live server:

- Source: `docs/API.md` of `crosspoint-reader/crosspoint-sync` at commit
  `e1049f8f1b06f1c87f8094e87935a7e76da0f411`.
  The per-device fixtures (`get/device_stats*.json`) use the same commit; docs/API.md is
  unchanged at `e017113fb1100b0e44d7c569de85492de22f8ee9`.
- No agent contacts a real sync server or uses its credentials to make or
  check these files.

## auth/

| File | From docs/API.md |
| --- | --- |
| `unauthorized.json` | "Error responses": every error body is `{"code": 2001, "message": "Unauthorized"}`; 401 means missing or invalid auth headers. |
| `counters_ack.json` | "Reading stats": `PUT /api/v1/stats/global` answers `{"until": ...}`, and the `counters/*` URLs add `counter_ids: 1`. |
| `legacy_ack.json` | The same answer without `counter_ids`, as an older server sends it. A client must treat it as not acknowledged. |
| `probe_offered.json` | The tests serve it as the answer to the bookmarks probe `GET /api/v1/bookmarks/{document}?cursor=0&limit=1` that `src/sync/SyncEngine.cpp` sends. docs/API.md states `sync_version: 2` and `cursor` only under "Clippings", which shares the delta-sync protocol with bookmarks. |
| `kosync_not_found.html` | Not from docs/API.md. A stock KOSync server has no `/api/v1` route, so it answers every request of the statistics with 404. The body is written by hand in the shape of the default error page of OpenResty, which that server runs on; it stands for any body that is not JSON. Only the status counts. |

docs/API.md gives no body for a 404 from a server without a route, so the other
tests send an empty one.

## Live captures (optional, owner only)

`capture.sh` saves real responses from a server the owner chooses, for
comparing with these fixtures. Only the owner runs it; agents never run it
against a real server. It reads the account from environment variables, never
from a file in the repository, and before saving it:

- drops every response header, so `x-auth-user`, `x-auth-key` and
  `Authorization` never reach the file;
- replaces the username, every `device_id` and every device name with placeholders;
- replaces book titles and document hashes with placeholders.

Check a capture by eye before you commit it.
