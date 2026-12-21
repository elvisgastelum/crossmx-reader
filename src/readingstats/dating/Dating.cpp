#if CROSSMX_READING_STATS

#include "Dating.h"

#include <HalStorage.h>
#include <Memory.h>

#include <algorithm>
#include <memory>

#include "readingstats/PageSidecar.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/StepLog.h"

namespace dating {
namespace {

using heldSessions::Held;

// Undated sessions of one earlier span, or of several folded together: their raw extent and where that
// extent ends once laid out.
struct Slot {
  uint32_t firstSpan;
  uint32_t lastSpan;
  int64_t minRaw;  // earliest raw start
  int64_t maxEnd;  // latest raw end
  int64_t limit;   // earliest start of a session of the span stamped after a step (network time); INT64_MAX if none
  int64_t end;     // network time the slot is laid out to end at
};

// The earliest known start held for one span (a manual one, or one its own steps date), or for several folded together.
struct Known {
  uint32_t firstSpan;
  uint32_t lastSpan;
  int64_t start;
};

// What one commit() call needs to date its batch. Rebuilt for every call from the held file, which keeps
// it right after a cut: it depends only on sessions that are still held, newest first.
struct Plan {
  Inputs in;
  const stepLog::Corrections* corrections;  // of the syncs so far; null while the clock policy is off
  bool manual;                              // building manual starts, not publishing
  int64_t delta;
  int64_t anchor;
  Slot slots[MAX_SLOTS];
  size_t slotCount;
  Known known[MAX_SLOTS];  // publishing only: known starts by span, oldest first
  size_t knownCount;
  int64_t currentFirst;  // publishing only: earliest start of a current-span session without a manual start
  int64_t taken[heldSessions::MAX_BATCH];  // starts of dated sessions that commit() will publish first
  size_t takenCount;
  size_t seen;  // held sessions visited so far while the plan is built
};

Slot* slotFor(Plan& plan, const uint32_t span) {
  for (size_t i = 0; i < plan.slotCount; ++i) {
    if (span >= plan.slots[i].firstSpan && span <= plan.slots[i].lastSpan) return &plan.slots[i];
  }
  return nullptr;
}

void addToSlot(Plan& plan, const Held& held) {
  if (Slot* slot = slotFor(plan, held.span)) {
    slot->minRaw = std::min(slot->minRaw, held.rawStart);
    slot->maxEnd = std::max({slot->maxEnd, held.rawEnd, held.rawStart});
    return;
  }
  if (plan.slotCount == MAX_SLOTS) {
    // Too many spans: fold the two oldest into one, laid out as a single span.
    Slot& first = plan.slots[0];
    const Slot& second = plan.slots[1];
    first.lastSpan = second.lastSpan;
    first.minRaw = std::min(first.minRaw, second.minRaw);
    first.maxEnd = std::max(first.maxEnd, second.maxEnd);
    first.limit = std::min(first.limit, second.limit);
    for (size_t i = 1; i + 1 < plan.slotCount; ++i) plan.slots[i] = plan.slots[i + 1];
    --plan.slotCount;
  }
  size_t at = plan.slotCount;
  while (at > 0 && plan.slots[at - 1].firstSpan > held.span) {
    plan.slots[at] = plan.slots[at - 1];
    --at;
  }
  plan.slots[at] = Slot{held.span, held.span, held.rawStart, std::max(held.rawEnd, held.rawStart), INT64_MAX, 0};
  ++plan.slotCount;
}

// The step that followed the session's stamp, or null when none is known.
const timeSource::Correction* correctionFor(const Plan& plan, const Held& held) {
  return plan.corrections ? plan.corrections->find(held.span, held.generation) : nullptr;
}

// The session's own network-time start, without counting back: corrected by the step that followed it, or by the
// first step of this power-on. A session stamped after a step and followed by no known one keeps its raw start,
// which is minutes off at most. False for a session of an earlier span whose only step is not known.
bool ownStart(const Plan& plan, const Held& held, int64_t& out) {
  if (const timeSource::Correction* step = correctionFor(plan, held)) {
    out = stepLog::correctedStart(*step, held.rawStart);
  } else if (held.generation > 0) {
    out = held.rawStart;
  } else if (held.span == plan.in.span) {
    out = held.rawStart + plan.delta;
  } else {
    return false;
  }
  return true;
}

// Stamped after the latest sync of this power-on, on a clock that drifts: only the next sync can date it.
bool waitsForSync(const Plan& plan, const Held& held) {
  return plan.corrections && held.span == plan.in.span && held.generation > 0 &&
         held.generation == plan.in.generation && !correctionFor(plan, held);
}

// Manual mode: an earlier span keeps the manual start it has; the current span is dated again.
bool keepsManualStart(const Plan& plan, const Held& held) {
  return plan.manual && held.manualStart != 0 && held.span != plan.in.span;
}

void addKnown(Plan& plan, const uint32_t span, const int64_t start) {
  for (size_t i = 0; i < plan.knownCount; ++i) {
    Known& known = plan.known[i];
    if (span >= known.firstSpan && span <= known.lastSpan) {
      known.start = std::min(known.start, start);
      return;
    }
  }
  if (plan.knownCount == MAX_SLOTS) {
    // Too many spans: fold the two oldest, like addToSlot.
    Known& first = plan.known[0];
    first.lastSpan = plan.known[1].lastSpan;
    first.start = std::min(first.start, plan.known[1].start);
    for (size_t i = 1; i + 1 < plan.knownCount; ++i) plan.known[i] = plan.known[i + 1];
    --plan.knownCount;
  }
  size_t at = plan.knownCount;
  while (at > 0 && plan.known[at - 1].firstSpan > span) {
    plan.known[at] = plan.known[at - 1];
    --at;
  }
  plan.known[at] = Known{span, span, start};
  ++plan.knownCount;
}

bool collectKnown(void* context, const Held& held) {
  Plan& plan = *static_cast<Plan*>(context);
  if (held.datedStart != 0) return true;
  if (held.manualStart != 0) {
    addKnown(plan, held.span, held.manualStart);
    return true;
  }
  int64_t start = 0;
  if (!ownStart(plan, held, start)) return true;
  if (held.span == plan.in.span) {
    plan.currentFirst = std::min(plan.currentFirst, start);
  } else if (plan.corrections) {
    addKnown(plan, held.span, start);  // the spans before it end no later than this
  }
  return true;
}

// The latest a manual start of `span` can be: the network time of the step, the first session of the current
// span, and the known starts of the later spans. A manual start past it is wrong and is not used.
int64_t manualBound(const Plan& plan, const uint32_t span) {
  int64_t bound = plan.in.stepAfter;
  if (span != plan.in.span) bound = std::min(bound, plan.currentFirst);
  for (size_t i = 0; i < plan.knownCount; ++i) {
    if (plan.known[i].firstSpan > span) bound = std::min(bound, plan.known[i].start);
  }
  return bound;
}

// Publishing: a manual start is the date unless it is past its bound.
bool usesManualStart(const Plan& plan, const Held& held) {
  return !plan.manual && held.manualStart != 0 && held.manualStart <= manualBound(plan, held.span);
}

bool collect(void* context, const Held& held) {
  Plan& plan = *static_cast<Plan*>(context);
  // commit() takes the first MAX_BATCH sessions in file order; the starts of those already dated are taken.
  const bool inBatch = plan.seen++ < heldSessions::MAX_BATCH;
  if (held.datedStart != 0) {
    if (inBatch) plan.taken[plan.takenCount++] = held.datedStart;
    return true;
  }
  if (keepsManualStart(plan, held)) return true;
  // A manual start that holds is the session's date, like a start already in network time.
  int64_t known = held.manualStart;
  const bool hasDate = usesManualStart(plan, held) || ownStart(plan, held, known);
  if (held.span == plan.in.span) {
    plan.anchor = std::min(plan.anchor, known);
  } else if (!hasDate) {
    addToSlot(plan, held);
  } else if (Slot* slot = slotFor(plan, held.span)) {
    // A session of an earlier span stamped after that power-on's step: its start is known, and the sessions
    // stamped before the step came first.
    slot->limit = std::min(slot->limit, known);
  }
  return true;
}

bool isTaken(const Plan& plan, const int64_t start) {
  for (size_t i = 0; i < plan.takenCount; ++i) {
    if (plan.taken[i] == start) return true;
  }
  uint16_t pages = 0;
  return PageSidecar::find(start, pages);
}

bool dateOne(void* context, const Held& held, int64_t& out) {
  Plan& plan = *static_cast<Plan*>(context);
  if (keepsManualStart(plan, held)) return false;
  if (plan.manual) {
    // Already network time, or corrected by a known step: a manual time has nothing to add. The offset is over the
    // clock of this step generation, so it does not fit a session stamped in another one.
    if (held.generation > 0 || correctionFor(plan, held)) return false;
    if (held.span == plan.in.span && held.generation != plan.in.generation) return false;
  } else if (waitsForSync(plan, held)) {
    return false;
  }
  int64_t start = 0;
  if (usesManualStart(plan, held)) {
    start = held.manualStart;
  } else if (ownStart(plan, held, start)) {
    // Dated by its own power-on.
  } else if (const Slot* slot = slotFor(plan, held.span)) {
    // Counted back from the slot's end, so it does not depend on the older sessions that may be gone.
    start = slot->end - (slot->maxEnd - held.rawStart);
  } else {
    return false;
  }
  while (isTaken(plan, start)) ++start;
  if (plan.takenCount < heldSessions::MAX_BATCH) plan.taken[plan.takenCount++] = start;
  out = start;
  return true;
}

PublishedFn publishedHook = nullptr;

uint16_t announcedThisCall = 0;
uint16_t announceLimit = MAX_ANNOUNCED_PER_CALL;

void announce(void*, const Held& held, const int64_t datedStart) {
  if (!publishedHook || announcedThisCall >= announceLimit) return;
  ++announcedThisCall;
  publishedHook(held, datedStart);
}

// The corrections dating needs, or none while the clock policy is off. False when they could not be read: dating
// without them would publish a drifted start.
bool loadCorrections(std::unique_ptr<stepLog::Corrections>& out) {
  if (!clockPolicy::keepsClock()) return true;
  out = makeUniqueNoThrow<stepLog::Corrections>();
  return out && stepLog::load(*out);
}

bool buildPlan(Plan& plan, const Inputs& in, const stepLog::Corrections* corrections, const bool manual) {
  // Not `plan = Plan{}`: that would build the whole struct on the stack first.
  plan.in = in;
  plan.corrections = corrections;
  plan.manual = manual;
  plan.delta = in.stepAfter - in.stepBefore;
  plan.anchor = in.stepAfter;
  plan.slotCount = 0;
  plan.knownCount = 0;
  plan.currentFirst = INT64_MAX;
  plan.takenCount = 0;
  plan.seen = 0;
  if (!manual && !heldSessions::forEach(collectKnown, &plan)) return false;
  if (!heldSessions::forEach(collect, &plan)) return false;
  // The newest earlier span ends at the anchor; each older one ends where the next one starts, and never
  // after a session of its own that is already in network time.
  int64_t cursor = plan.anchor;
  for (size_t i = plan.slotCount; i-- > 0;) {
    plan.slots[i].end = std::min({cursor, plan.slots[i].limit, manualBound(plan, plan.slots[i].lastSpan)});
    cursor = plan.slots[i].end - (plan.slots[i].maxEnd - plan.slots[i].minRaw);
  }
  return true;
}

}  // namespace

void setPublished(const PublishedFn published) { publishedHook = published; }

Inputs inputsFrom(const timeSource::Snapshot& snapshot) {
  return Inputs{snapshot.hasStep, snapshot.span, snapshot.step.before, snapshot.step.after, snapshot.generation};
}

Result dateAndPublish(const Inputs& inputs, const size_t maxPasses, const uint16_t announceBudget) {
  Result result;
  announcedThisCall = 0;
  announceLimit = announceBudget;
  if (!inputs.hasStep) {
    result.waiting = true;
    result.needsStep = true;
    result.held = heldSessions::count();
    return result;
  }
  auto plan = makeUniqueNoThrow<Plan>();
  std::unique_ptr<stepLog::Corrections> corrections;
  if (!plan || !loadCorrections(corrections)) {
    result.ok = false;
    result.held = heldSessions::count();
    return result;
  }
  size_t pass = 0;
  for (; pass < maxPasses; ++pass) {
    if (!buildPlan(*plan, inputs, corrections.get(), false)) {
      result.ok = false;
      break;
    }
    const heldSessions::Commit commit = heldSessions::commit(dateOne, plan.get(), announce, nullptr);
    result.published = static_cast<uint16_t>(result.published + commit.published);
    if (!commit.ok) {
      result.ok = false;
      break;
    }
    // A full batch with nothing published cannot move on: stop instead of asking again.
    if (!commit.more || commit.published == 0) break;
  }
  result.more = pass == maxPasses;
  result.announced = announcedThisCall;
  result.held = heldSessions::count();
  return result;
}

bool applyManual(const Inputs& manualAsStep, const uint32_t offsetGeneration) {
  auto plan = makeUniqueNoThrow<Plan>();
  std::unique_ptr<stepLog::Corrections> corrections;
  if (!plan || !loadCorrections(corrections)) return false;
  if (!buildPlan(*plan, manualAsStep, corrections.get(), true)) return false;
  return heldSessions::applyManualStarts(dateOne, plan.get(), offsetGeneration);
}

namespace {
// The manual start a check makes final: the record's own, or moved by the difference when the check corrected it.
// Only a record of the checked setting counts; writing generation 0 marks a start as checked, so a cut between
// the rewrite and the end of the check never moves a start twice.
bool finalStart(void* context, const Held& held, int64_t& out) {
  const manualClock::Due& due = *static_cast<const manualClock::Due*>(context);
  if (due.offsetGeneration == 0 || held.manualStart == 0 || held.manualGeneration != due.offsetGeneration) {
    return false;
  }
  out = due.outcome == manualClock::Outcome::CORRECTED ? held.manualStart + due.diff : held.manualStart;
  return true;
}
}  // namespace

Result dateAndPublish(const size_t maxPasses, const uint16_t announceBudget) {
  // A failed save does not stop the dating: the corrections are still queued, and stepLog::load reads the queue.
  const bool saved = stepLog::save();
  manualClock::Due due;
  if (manualClock::checkDue(due)) {
    if (!heldSessions::applyManualStarts(finalStart, &due, 0)) {
      Result failed;
      failed.ok = false;
      failed.held = heldSessions::count();
      return failed;
    }
    manualClock::finishCheck(due);
  } else if (manualClock::checkPending()) {
    Result waiting;
    waiting.ok = saved;
    waiting.waiting = true;
    waiting.needsStep = manualClock::checkAwaitsStep();
    waiting.held = heldSessions::count();
    return waiting;
  }
  // The snapshot comes before the corrections are read: a step between the two is then a known one.
  Result result = dateAndPublish(inputsFrom(timeSource::snapshot()), maxPasses, announceBudget);
  result.ok = result.ok && saved;
  return result;
}

}  // namespace dating

#endif
