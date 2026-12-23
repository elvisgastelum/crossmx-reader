# Reader hooks

Forward page turns and the page sidecar (RST-12, RST-35), Go back (SV2-9) and the kept question (SV2-28).

| File | Line | Why |
| --- | --- | --- |
| src/activities/reader/ReaderSession.h | 5 | Includes the session stamp tag. |
| src/activities/reader/ReaderSession.h | 41 | Adds the forward page counter, its getter and `noteTurns` to the reading session, and the span and step generation tags of the stamps (IRS-10). |
| src/activities/reader/ReaderSession.cpp | 16 | Counts each successful forward turn, the call XTC and single EPUB turns make. |
| src/activities/reader/ReaderSession.cpp | 21 | Adds `noteTurns`, which counts every successful forward turn of a queued run. |
| src/activities/reader/ReaderSession.cpp | 41 | The session start takes the tag of the anchor it takes its time from (IRS-10). |
| src/activities/reader/ReaderSession.cpp | 55 | Keeps the tag of the stamp that becomes the next anchor (IRS-10). |
| src/activities/reader/ReaderSession.cpp | 75 | Clears the forward page counter and the stamp tags when the session resets. |
| src/activities/reader/EpubReaderActivity.cpp | 272 | Applies a kept position before the saved page is read, and holds the book back while its question is open (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 366 | Opens the Go back state of the book once it is loaded (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 372 | `loopKeptQuestion()`: input and answer of the kept question, then the book load (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 449 | Passes the label of "Go back to 38%" to the list menu (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 853 | Saves the pages turned in the last loop pass toward the end of Go back (SV2-9). An open kept question then takes the pass (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 1178 | Keeps the length of a queued turn run before it is drained. |
| src/activities/reader/EpubReaderActivity.cpp | 1187 | Reports every successful turn of a queued run to `noteTurns`. |
| src/activities/reader/EpubReaderActivity.cpp | 1460 | Selecting the entry restores the old position (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 1578 | Keeps Go back while the plugin-only sync screen replaces the reader (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 1632 | Keeps Go back while the sync screen replaces the reader (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 1703 | Counts a forward turn for Go back, in the one function every page turn passes (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 1770 | Keeps the reader open while the kept question shows (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 1838 | Draws the kept question instead of the page (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 3609 | Puts the entry first in the toolbar's More panel (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 3615 | Gives that row its text with the old percent (SV2-9). |
| src/activities/reader/EpubReaderActivity.cpp | 3843 | `onExit`: closing the book ends Go back, unless it is left for sleep or for a sync (SV2-9). A book left at the kept question stays the last open one (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 3853 | Marks the exit that follows as sleep and saves the turned pages (SV2-9). Sleep on the kept question means "Stay" (SV2-28). |
| src/activities/reader/EpubReaderActivity.cpp | 3980 | The `reader.exit` event reports the saved percent when the reader is left at the kept question (SV2-28). |
| src/activities/reader/EpubReaderActivity.h | 24 | Includes `GoBack` (SV2-9) and `KeptQuestion` (SV2-28). |
| src/activities/reader/EpubReaderActivity.h | 147 | Holds the Go back state of the open book (SV2-9) and the kept question (SV2-28). |
| src/activities/reader/EpubReaderActivity.h | 321 | Declares the `onExit` override (SV2-9). |
| src/activities/reader/EpubReaderMenuActivity.h | 34 | The `GO_BACK` menu action (SV2-9). |
| src/activities/reader/EpubReaderMenuActivity.h | 51 | Adds the label argument to the constructor (SV2-9). |
| src/activities/reader/EpubReaderMenuActivity.h | 68 | One more slot in the fixed row array, for the entry (SV2-9). |
| src/activities/reader/EpubReaderMenuActivity.cpp | 23 | Takes the label (SV2-9). |
| src/activities/reader/EpubReaderMenuActivity.cpp | 36 | Adds the entry as the first row (SV2-9). |
| src/activities/reader/EpubReaderMenuActivity.cpp | 40 | Sets the text of that row to the label (SV2-9). |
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

## Go back (SV2-9)

After an automatic move the reader menu offers "Go back to 38%", with the percent from before the move. It is the first
row of the list menu and of the toolbar's More panel. `wakeSync` records the move with
`pendingPosition::recordMove()`.

The move is in the pending-position file (`src/readingstats/sync/PendingPosition.h`). `GoBack`
(`src/readingstats/sync/GoBack.{h,cpp}`) is the part the open reader holds: whether to offer it, and the label in one
fixed buffer that both menus show.

- `open()` runs at the end of `loadBook()`. Without a pending-position file it does not compute the document id. A move
  of another book ends here. Code that records a move while the book is open must call `open()` again.
- Selecting the entry marks the move used and restores the old position. The text offset decides the page. Without one
  it is the old page number, scaled to the new page count only when the chapter has to be laid out again. A position at
  the end of the book opens the last page, as when the book is opened.
- Every successful forward turn counts: single, automatic, queued or from a Bluetooth page turner. Chapter skips, jumps
  and back turns do not. After 2 the entry is gone. The turn itself touches no file; the next loop pass saves the count,
  so the page is drawn first. Without an open move nothing is saved.
- Leaving the book ends it in `onExit()`. Sleep and the sync screen, which returns to the book, set `keepGoBack` first.

Known limit: only an open reader can end the move. If the device wakes to Home, or the user goes Home from the sync
screen, the move stays, and the entry shows when the same book is opened next. Opening another EPUB ends it, but an XTC
book does not, because it has its own reader. Home does not end it by itself, because a sync at wake may move the
position before any book is open.

Changed in place, also in a flag-off build, with the same behavior: a comma after the last `MenuAction` in
`EpubReaderMenuActivity.h`, and line breaks around the hooks in the constructor of `EpubReaderMenuActivity` and its call.

Test: `test/reading_stats/reader_menu/`.

## Kept question at book open (SV2-28)

The sync at sleep, a wake to Home, a wake ended with the power button and the silent wake of the X4 keep a
further position of the server in the pending-position file ([sync.md](sync.md#book-step-without-a-screen-sv2-16)). Every open of an EPUB looks at it
first: `loadBook()` calls `readingstats::KeptQuestion::atOpen()` (`src/readingstats/ui/KeptQuestion.{h,cpp}`), which runs
`wakeSync::applyKept()`. No Wi-Fi is used. Without the file this costs two file checks; the record of another book is
left alone.

- Smart Sync: the saved page is moved before the reader reads it, so the book opens there and Go back is offered.
- Ask Every Time: the box of the page at wake shows on an empty screen, in the orientation of the reader. The book is not
  loaded yet, so it opens by the usual path after the answer, and an answer needs no position hand-over. No reading
  session runs meanwhile, and a Bluetooth remote turns no page.
- "Continue" writes the page and the move for Go back; "Stay" stores the record as handled. Both clear the kept record.
  When "Continue" cannot be saved, the book opens on the old page with the save error, and the next open asks again.
- Sleep on the question means "Stay", as on the page at wake, and the next wake opens this book. Leaving with Home keeps
  the question. In both cases `onExit()` keeps the book as the last open one, for the next sync. Sleep
  sets it earlier too, because the `sleep.enter` event reads it before `onExit()`. The reader asks at most once per open.

`PositionQuestion` (`src/readingstats/ui/PositionQuestion.{h,cpp}`) is the part shared with the page at wake: the texts,
the button hints, and no input until the box is on the panel and nothing was held for 150 ms.

The question object is on the heap from the open until the book load after the answer has ended, or until the reader
closes. It is part of the reader and not a pushed activity: at boot the reader can loop and draw before a push takes
effect, so it would need the same guards for a book that is not loaded.

Tests: `test/reading_stats/pending_question/`; the order in the reader: `test/test_sleep_paths.py`.
