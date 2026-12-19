#if CROSSMX_READING_STATS

#include "Dating.h"

#include <HalStorage.h>
#include <Memory.h>

#include <algorithm>

#include "readingstats/PageSidecar.h"
#include "readingstats/held/HeldSessions.h"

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

// What one commit() call needs to date its batch. Rebuilt for every call from the held file, which keeps
// it right after a cut: it depends only on sessions that are still held, newest first.
struct Plan {
  Inputs in;
  bool manual;  // building manual starts, not publishing
  int64_t delta;
  int64_t anchor;
  Slot slots[MAX_SLOTS];
  size_t slotCount;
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

// A held start the current power-on's first step puts right: raw + delta before the step, raw after.
int64_t currentSpanStart(const Plan& plan, const Held& held) {
  return held.generation > 0 ? held.rawStart : held.rawStart + plan.delta;
}

// A manual start stays with its record, unless a manual set is re-dating the current span.
bool keepsManualStart(const Plan& plan, const Held& held) {
  return held.manualStart != 0 && !(plan.manual && held.span == plan.in.span);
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
  if (held.span == plan.in.span) {
    plan.anchor = std::min(plan.anchor, currentSpanStart(plan, held));
  } else if (held.generation == 0) {
    addToSlot(plan, held);
  } else if (Slot* slot = slotFor(plan, held.span)) {
    // A session of an earlier span stamped after that power-on's step: its raw start is network time, and
    // the sessions stamped before the step came first.
    slot->limit = std::min(slot->limit, held.rawStart);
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
  if (plan.manual && held.generation > 0) return false;
  int64_t start;
  if (held.generation > 0) {
    start = held.rawStart;
  } else if (held.span == plan.in.span) {
    start = held.rawStart + plan.delta;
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

bool buildPlan(Plan& plan, const Inputs& in, const bool manual) {
  // Not `plan = Plan{}`: that would build the whole struct on the stack first.
  plan.in = in;
  plan.manual = manual;
  plan.delta = in.stepAfter - in.stepBefore;
  plan.anchor = in.stepAfter;
  plan.slotCount = 0;
  plan.takenCount = 0;
  plan.seen = 0;
  if (!heldSessions::forEach(collect, &plan)) return false;
  // The newest earlier span ends at the anchor; each older one ends where the next one starts, and never
  // after a session of its own that is already in network time.
  int64_t cursor = plan.anchor;
  for (size_t i = plan.slotCount; i-- > 0;) {
    plan.slots[i].end = std::min(cursor, plan.slots[i].limit);
    cursor = plan.slots[i].end - (plan.slots[i].maxEnd - plan.slots[i].minRaw);
  }
  return true;
}

}  // namespace

void setPublished(const PublishedFn published) { publishedHook = published; }

Inputs inputsFrom(const timeSource::Snapshot& snapshot) {
  return Inputs{snapshot.hasStep, snapshot.span, snapshot.step.before, snapshot.step.after};
}

Result dateAndPublish(const Inputs& inputs, const size_t maxPasses, const uint16_t announceBudget) {
  Result result;
  announcedThisCall = 0;
  announceLimit = announceBudget;
  if (!inputs.hasStep) {
    result.waiting = true;
    result.held = heldSessions::count();
    return result;
  }
  auto plan = makeUniqueNoThrow<Plan>();
  if (!plan) {
    result.ok = false;
    result.held = heldSessions::count();
    return result;
  }
  size_t pass = 0;
  for (; pass < maxPasses; ++pass) {
    if (!buildPlan(*plan, inputs, false)) {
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
  if (!plan || !buildPlan(*plan, manualAsStep, true)) return false;
  return heldSessions::applyManualStarts(dateOne, plan.get(), offsetGeneration);
}

Result dateAndPublish(const size_t maxPasses, const uint16_t announceBudget) {
  return dateAndPublish(inputsFrom(timeSource::snapshot()), maxPasses, announceBudget);
}

}  // namespace dating

#endif
