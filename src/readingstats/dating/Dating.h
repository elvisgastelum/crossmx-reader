#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/TimeSource.h"

// The one entry that dates held reading sessions and publishes them: it gives each held session its
// network-time start, appends its page count to the sidecar and its line to the session log (through
// heldSessions::commit), and only then returns, so the caller can upload what the log now holds. The
// session log is only ever appended to.
//
// Dating follows the power-on span a session was stamped in. A held session carries its raw system-clock
// start, the span id and the SNTP step generation at that start (timeSource):
//
//  - Generation above 0: stamped after a step, so the raw stamp is network time already. Dated as it is. When the
//    clock keeps running in sleep (clockPolicy) see "Clock policy on" below.
//  - Generation 0 in the current span: stamped before the first step of this power-on. Dated by the step,
//    raw + (after - before). A session that began before the step and ended after it is still in this
//    group: its generation was read at its start. A second step in the same span changes nothing: only the
//    first step is kept, and a started session is never shifted twice.
//  - Generation 0 in an earlier span (a power loss since): the step of that power-on was lost with the
//    RTC memory, so the span is counted back from the latest sync. Earlier spans, ordered by span id,
//    are laid end to end, the newest ending where the current span's first session starts (or at the
//    step, when it is earlier); inside a span the raw gaps between sessions are kept. A span counts
//    back from its end, so what is published first (the oldest) never moves what is left. A span
//    that also holds sessions stamped after a step of its own power-on ends no later than the first of
//    those, which are already in network time.
//
// Span ids are read as growing. When NVS fails the id is random (timeSource), and then two spans may swap
// places or share an id: the dates of those sessions are approximate.
//
// Clock policy on: the clock drifts for days in one span, so a session is dated by the step that followed it, from
// the saved corrections (stepLog):
//
//  - Generation above 0 with a following step: the correction of that step, shared by the time passed since the step
//    before it (stepLog::correctedStart).
//  - Generation above 0 in the current span with no step since: it stays held until the next one.
//  - Generation above 0 in an earlier span with no step since (the battery was cut first): its raw start, minutes off
//    at most. The step of the later power-on is never used for it.
//  - Generation 0 in an earlier span whose first step was saved: that whole correction, not counted back.
//  - A correction that is lost although its step came (the file damaged or full): the raw start for generation above 0;
//    generation 0 is dated as with the policy off.
//
// Every start is forced unique, +1 s while it matches a start dated in the same batch or already in the
// page sidecar.
//
// A held session with a manual start (a manual clock setting, see applyManual) is committed with that start. It is
// final once the 10-minute check ran (generation 0), or unchecked when its manual clock was lost to a power loss.
// A manual start past its bound is wrong and ignored: the network time of the step, the first start of the current
// span, or the manual start of a later span. Such a session is dated as if it had none, and an earlier-span one is
// counted back with its span.
//
// The entry form first runs the manual time check (manualClock::checkDue): it makes the manual starts of the
// checked setting final, moved by the difference when the check corrected the clock, and only then publishes.
// While a check is pending and network time has not arrived, nothing is published: `waiting` is set.
//
// Without a step in this power-on (never synced, or the network time did not arrive) nothing is dated
// and nothing is published: `waiting` is set and the sessions stay held.
//
// Idempotent: a session keeps the start it was first dated with (heldSessions stores it before any line
// is written), a second call dates and appends nothing it already did, and a cut in the middle is carried
// on by the next call. The step and generation come from timeSource (RTC memory), never from RAM.
//
// Run it before TLS starts and before the framebuffer loan: it needs the heap and the SD card only.
namespace dating {

// Spans counted back at once. More are folded into the oldest, which then lays out as one span.
constexpr size_t MAX_SLOTS = 32;
// Batches one call publishes (heldSessions::MAX_BATCH sessions each) before it says `more`.
constexpr size_t MAX_PASSES = 128;

struct Inputs {
  bool hasStep;             // this power-on has a first SNTP step
  uint32_t span;            // the current power-on span
  int64_t stepBefore;       // system time just before the first step
  int64_t stepAfter;        // network time the first step set
  uint32_t generation = 0;  // step generation now: a session stamped in it has seen no later step
};

struct Result {
  uint16_t published = 0;  // sessions moved to the sidecar and the log
  uint16_t announced = 0;  // sessions whose plugin event was queued (at most MAX_ANNOUNCED_PER_CALL)
  size_t held = 0;         // sessions still held afterwards
  bool ok = true;          // false when a step failed; what is left is safe to retry
  bool waiting = false;    // no step yet, or a manual time check is pending: nothing could be dated
  bool needsStep = false;  // with waiting: only a new step can change that, so there is nothing to retry before it
  bool more = false;       // the pass limit was reached with sessions left to date
};

// One dating run queues at most this many plugin events: the plugin outbox holds about 4 KB and drops everything once
// it is over that, so a backlog announced in one go would erase its own first events and the other queued ones.
// The sessions past the limit are still dated and logged, just without an event.
constexpr uint16_t MAX_ANNOUNCED_PER_CALL = 6;

Inputs inputsFrom(const timeSource::Snapshot& snapshot);

// Runs once for each session right after its line reached the session log (heldSessions::commit), with the
// start that line carries. The plugin event of a dated session hangs here. At most once per session, see
// heldSessions::commit. Null by default, so host tests and flag-off paths announce nothing.
using PublishedFn = void (*)(const heldSessions::Held& held, int64_t datedStart);
void setPublished(PublishedFn published);

// The testable form. At most `maxPasses` batches of heldSessions::MAX_BATCH; `more` says some were left.
// `announceBudget` is how many plugin events this call may still queue (see MAX_ANNOUNCED_PER_CALL).
Result dateAndPublish(const Inputs& inputs, size_t maxPasses = MAX_PASSES,
                      uint16_t announceBudget = MAX_ANNOUNCED_PER_CALL);

// Gives every held record that is not dated its provisional manual start, counted like a step at `manualAsStep`
// (hasStep true, stepBefore the raw time now, stepAfter the manual time now, generation the current one), and the
// offset generation. Records of an earlier span that already have a manual start keep it; current-span records are
// dated again. Nothing is published. Heap: one Plan, freed on return. False when it could not.
bool applyManual(const Inputs& manualAsStep, uint32_t offsetGeneration);

// The entry sync paths call: saves the queued corrections (stepLog::save), then reads the span, generation and first
// step from timeSource. Sessions that wait for the next sync are not an error: they are counted in `held`.
Result dateAndPublish(size_t maxPasses = MAX_PASSES, uint16_t announceBudget = MAX_ANNOUNCED_PER_CALL);

}  // namespace dating

#endif
