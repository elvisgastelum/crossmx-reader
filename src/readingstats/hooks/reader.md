# Reader hooks

Forward page turns and the page sidecar (RST-12, RST-35).

| File | Line | Why |
| --- | --- | --- |
| src/activities/reader/ReaderSession.h | 5 | Includes the session stamp tag. |
| src/activities/reader/ReaderSession.h | 41 | Adds the forward page counter, its getter and `noteTurns` to the reading session, and the span and step generation tags of the stamps (IRS-10). |
| src/activities/reader/ReaderSession.cpp | 16 | Counts each successful forward turn, the call XTC and single EPUB turns make. |
| src/activities/reader/ReaderSession.cpp | 21 | Adds `noteTurns`, which counts every successful forward turn of a queued run. |
| src/activities/reader/ReaderSession.cpp | 41 | The session start takes the tag of the anchor it takes its time from (IRS-10). |
| src/activities/reader/ReaderSession.cpp | 55 | Keeps the tag of the stamp that becomes the next anchor (IRS-10). |
| src/activities/reader/ReaderSession.cpp | 75 | Clears the forward page counter and the stamp tags when the session resets. |
| src/activities/reader/EpubReaderActivity.cpp | 1113 | Keeps the length of a queued turn run before it is drained. |
| src/activities/reader/EpubReaderActivity.cpp | 1122 | Reports every successful turn of a queued run to `noteTurns`. |
| src/activities/reader/ReaderActivity.cpp | 22 | Includes the page sidecar and the session stamp. |
| src/activities/reader/ReaderActivity.cpp | 29 | `stampRender`: stamps a finished render with the chip date or raw clock, plus span and step generation (IRS-10). |
| src/activities/reader/ReaderActivity.cpp | 165 | At the flush, holds a session whose start was no date yet; otherwise writes the page count to the sidecar and the session on as before (IRS-10). |
| src/activities/reader/ReaderActivity.cpp | 324 | The end-of-book render calls `stampRender` in place of `readingSessionLog::clockNow` (IRS-10). |
| src/activities/reader/ReaderActivity.cpp | 335 | The page render calls `stampRender` in place of `readingSessionLog::clockNow` (IRS-10). |
| src/sync/ReadingSessionLog.h | 32 | Declares `setRawDeviceTime`, the hook that lets the upload take `device_time` from the fork's time state (IRS-25). |
| src/sync/ReadingSessionLog.cpp | 100 | Holds the `setRawDeviceTime` function pointer (IRS-25). |
| src/sync/ReadingSessionLog.cpp | 258 | In a trusted span, a non-chip upload batch sends `device_time` from raw `time()` instead of the floor-clamped trusted clock (IRS-25). |

## Session stamp and flush (IRS-10)

Every finished render takes a stamp (`sessionStamp::take`,
`src/readingstats/session/SessionStamp.{h,cpp}`): the clock chip's date while it
holds a plausible one (`clk=1` in the log), otherwise the raw `time()`, never 0.
It carries the power-on span and SNTP step generation read at that moment, and
whether a step already happened this power-on (`trusted`). The session start takes
the stamp of its anchor, like its time, so a session that begins before a step and
ends after it still carries the generation it began in.

At the flush (`ReaderActivity::flushReaderSession`), after the 10 s check:

- start from the chip: appended as before (`clk=1`);
- start in a trusted span, no step since (same span and generation): appended as
  before, `clk` absent;
- anything else (no step yet, or a step since the start, or an earlier span): held
  in `reading_held_v1.bin` with its start span and generation, with its page
  count. `dating::dateAndPublish` shifts it by the step of that span and writes
  the sidecar record and the log line together.

Known limits:

- A held session emits no `reader.session` plugin event: its start is not a date
  yet. The binary document hash is kept in the held record for a later story.
- The clock chip is read through `timeState::chipEpoch`, so a chip with no plausible
  date (unset, or before 2025) is treated as no chip and uses the hold method; once
  it is set again it is used directly.
- `readingSessionLog::clockNow` is unchanged: upload and the stats screens still use
  it as "now". Only the session stamps stopped using it.
- A step that lands during a render stamp is handled by `timeSource::beginStep`,
  called by the SNTP step override before it sets the clock: the stamp waits while a
  step is under way, and reads the span record on both sides of the clock and retries
  when a step finished in between. Without it a post-step time could pair with a
  pre-step record and be dated twice.
- A path longer than 400 bytes is held as empty (the log drops it too).

## device_time in the upload (IRS-25)

`readingSessionLog::upload` ends each batch with `device_time`, the clock the batch's
starts came from, read as it is sent. Before: a batch without `clk` sent
`trustedtime::trustedNow()`, the floor-clamped clock. Now every such line is network time
already (stamped from raw `time()` after an SNTP step, or dated from the step before it
was logged), so `deviceTime::forSystemClockBatch` (`src/readingstats/time/DeviceTime.{h,cpp}`,
registered at boot with `readingSessionLog::setRawDeviceTime`) decides:

- While the system clock is trusted network time (`timeSource::Snapshot::trustedAt`): raw `time()`,
  with no floor and no manual offset. The floor can sit ahead of real time, and the server
  would move the dated batch back again by that amount.
- Before a step this power-on, or 6 hours after the last one with the clock policy on: no
  `device_time` at all. The floor or an estimated clock
  is not something the dated sessions can be compared with. (An older server, or this
  firmware without the flag, treats a missing field as "no reading", as it does for a clock
  that was never set.)

Chip batches (`clk=1`) are unchanged: the chip reading, and none while it is unreadable.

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
