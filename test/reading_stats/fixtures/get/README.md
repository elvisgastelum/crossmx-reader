# Stats GET fixtures

Bodies for `test/reading_stats/parse`, written by hand from the examples in
crosspoint-sync `docs/API.md` at commit
`e1049f8f1b06f1c87f8094e87935a7e76da0f411` (see [../README.md](../README.md)).
The examples use `...` as placeholders; here they hold valid values.

| File | From docs/API.md |
| --- | --- |
| `summary.json` | `GET /api/v1/stats/summary` example. `tod`, `dow` and `history_b64` (92 bytes: the newest 6 days and a 21-day run) are filled in. |
| `overview.json` | `GET /api/v1/stats/overview` example. `history_b64` is 46 bytes for `days: 365`, with the newest 2 days set. |
| `activity.json` | `GET /api/v1/stats/activity` example, with a 32-hex `document`. |
| `book_activity.json` | `GET /api/v1/stats/books/{document}/activity` example, with a 32-hex `document`. |

Broken copies of those examples:

| File | Change |
| --- | --- |
| `summary_malformed.json` | Cut in half: not valid JSON. |
| `summary_missing_seconds.json` | No `seconds`. |
| `overview_missing_anchor_day.json` | No `anchor_day`. |
| `activity_missing_books.json` | No `books`. |
| `book_activity_missing_document.json` | No `document`. |
| `overview_too_deep.json` | Adds a `groups` object (as `group_by` would): one level deeper than the overview parser allows. |
| `activity_too_deep.json` | Adds an object inside `days[].books[]`: one level deeper than the activity parser allows. |

The tests build oversized bodies by padding these files with spaces, so no
32 KiB file is stored.
