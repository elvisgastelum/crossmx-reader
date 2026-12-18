# Stats upload fixtures

Request bodies and answers for `test/reading_stats/upload/`. Written by hand
from crosspoint-sync `docs/API.md` at commit
`e1049f8f1b06f1c87f8094e87935a7e76da0f411` ("Reading stats",
`PUT /api/v1/stats/global` and `PUT /api/v1/stats/books`, whose shapes the
`counters/*` URLs reuse with a `counter_id` on the snapshot, each book item and
each `daily` item). Never captured from a live server.

| File | What it is |
| --- | --- |
| `counters_global_x4.json` | The expected `PUT /api/v1/stats/counters/global` body for the X4 log of the tests: no clock chip, three SNTP-dated sessions on 2026-10-31 and 2026-11-01 and one session stamped before any clock was set. `tod`, `dow`, `anchor_day`, `history_b64` and `streak` come from the dated sessions. |
| `counters_books_x4.json` | The expected `PUT /api/v1/stats/counters/books` body for the same log. `start_date` and `finished_date` are midnight UTC of the local day, as `docs/guides/crossink-stats-sync.md` at the same commit asks. |
| `books_ack.json` | The books answer: `until`, `accepted`, `accepted_daily` and `counter_ids: 1`. |

The `counter_id` is the test's deterministic random stub, and `device_id` is the
test MAC (`harness/esp_mac.h`).
