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
| `device_stats.json` | `GET /api/v1/stats/global?device_id=&since=`. docs/API.md gives its shape in prose only (`{"devices": [{"device_id", "device", "updated_at", "stats": {...}}], "until": ...}`), so `stats` is the `PUT /api/v1/stats/global` example and `stats.daily` uses the `{"date", "seconds"}` items of `PUT /api/v1/stats/books` ("the same shape as the global upload's"). The days: 84 and 83 days before the newest (one dropped, one kept), the day before it, the newest day twice (900 and 300), and an invalid `2026-13-01`. |
| `device_books.json` | `GET /api/v1/stats/books?device_id=&limit=&cursor=&since=`. From the example at docs/API.md commit `cbe191ee09907eab4ba8b565a20930b8db1526fa` (the older fixtures stay at their commit), with the `"...": "..."` placeholder in `stats` filled from the `PUT /api/v1/stats/books` item. Two items of device `A1B2C3D4` with 32-hex documents, `next` and `until`. The first one's `daily` has valid days, a day with no seconds and an invalid `2026-13-01`; `daily` is part of the documented shape but is not read. The second has no `daily`. |
| `device_books_last_page.json` | The same answer with `next` null: the last page. |
| `progress_page.json` | `GET /api/v1/progress?limit=&cursor=`, at docs/API.md commit `c5885df6d307e77d5dcfd8bf4e8aadf09d12ff9f`. The example item with a 32-hex `document` and the status, cover and Hardcover fields the text lists, then an item whose book details are all `null`. `next` is set. |
| `progress_last_page.json` | One more item, with `next` null: the last page. |

Broken copies of those examples:

| File | Change |
| --- | --- |
| `summary_malformed.json` | Cut in half: not valid JSON. |
| `summary_missing_seconds.json` | No `seconds`. |
| `overview_missing_anchor_day.json` | No `anchor_day`. |
| `activity_missing_books.json` | No `books`. |
| `book_activity_missing_document.json` | No `document`. |
| `device_stats_empty.json` | `devices` is empty: the device has no snapshot. |
| `device_stats_missing_seconds.json` | No `stats.seconds`. |
| `device_stats_other_device.json` | The one entry has another `device_id` than the one asked for. |
| `overview_too_deep.json` | Adds a `groups` object (as `group_by` would): one level deeper than the overview parser allows. |
| `activity_too_deep.json` | Adds an object inside `days[].books[]`: one level deeper than the activity parser allows. |

The tests build oversized bodies by padding these files with spaces, so no
32 KiB file is stored.
