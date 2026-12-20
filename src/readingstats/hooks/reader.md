# Reader hooks

Forward page turns and the page sidecar (RST-12, RST-35).

| File | Line | Why |
| --- | --- | --- |
| src/activities/reader/ReaderSession.h | 37 | Adds the forward page counter, its getter and `noteTurns` to the reading session. |
| src/activities/reader/ReaderSession.cpp | 16 | Counts each successful forward turn, the call XTC and single EPUB turns make. |
| src/activities/reader/ReaderSession.cpp | 21 | Adds `noteTurns`, which counts every successful forward turn of a queued run. |
| src/activities/reader/ReaderSession.cpp | 69 | Clears the forward page counter when the session resets. |
| src/activities/reader/EpubReaderActivity.cpp | 1102 | Keeps the length of a queued turn run before it is drained. |
| src/activities/reader/EpubReaderActivity.cpp | 1111 | Reports every successful turn of a queued run to `noteTurns`. |
| src/activities/reader/ReaderActivity.cpp | 22 | Includes the page sidecar. |
| src/activities/reader/ReaderActivity.cpp | 147 | Writes the session's page count to the sidecar when the session is flushed. |

## What counts

`ReaderSession::noteTurn(forward, succeeded)` adds one page when both are true.
XTC and single EPUB turns call it through `ReaderActivity::notePageTurn`.
EPUB drains taps queued while the panel was busy in one pass before one
render (`EpubReaderActivity.cpp`, `applyQueuedTurns`); that pass calls
`ReaderSession::noteTurns(forward, succeededTurns)`, which tracks activity
like one `noteTurn` call and adds one page per successful forward turn. Back
turns, chapter skips (XTC skips pass `forward=false`) and re-renders do not
count. The counter stops at 65535.

## Page sidecar

`src/readingstats/PageSidecar.h` writes `/.crosspoint/reading_pages.bin`,
little-endian:

- byte 0: format version, `1`;
- then one 6-byte record per flushed session: `uint32` session start (Unix
  seconds, equal to `start` in `reading_sessions.jsonl`) and `uint16` forward
  pages.

A record is written for every session that passes `isEmitWorthy`, just
before its session log line. If the log then drops the session, the record has
no matching line and is never read. The file is never trimmed, like the
session log it joins to: 6 bytes per session. A partial record left by a power
cut is cut off before the next append. A file with another version byte is
started over; a failed read of that byte leaves the file as it is and skips
the record. `PageSidecar::find` returns false for sessions with no record, for
example sessions read before this feature.

Pages per minute is forward pages / active reading minutes
(`PageSidecar::pagesPerMinuteTenths`). Every successful forward turn counts,
but active minutes only grow after a page was shown for at least 2 seconds, so
quick flips raise pages per minute.
