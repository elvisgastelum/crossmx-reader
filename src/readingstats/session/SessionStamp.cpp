#if CROSSMX_READING_STATS

#include "SessionStamp.h"

#include <Arduino.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "readingstats/dating/UploadDating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace sessionStamp {

namespace {
constexpr int MAX_ATTEMPTS = 50;
}  // namespace

Stamp stampFrom(const Inputs& in) {
  Stamp stamp;
  stamp.tag.span = in.span;
  stamp.tag.generation = in.generation;
  if (in.chipPlausible) {
    stamp.epoch = in.chipEpoch;
    stamp.fromChip = true;
    stamp.tag.trusted = true;
    return stamp;
  }
  // Never 0 or negative: the held store takes a start above 0, and a session needs one to count.
  stamp.epoch = std::max<int64_t>(in.rawNow, 1);
  stamp.tag.trusted = in.syncTrusted;
  return stamp;
}

Stamp take() {
  // A step lands from the SNTP task: it sets the clock, then records the step. The record and time() are
  // two reads, so a stamp is only taken when no step is under way (timeSource::beginStep) and none finished
  // between the two reads of the record. Otherwise it would pair a post-step time with a pre-step record
  // (dated twice) or the reverse. A step takes milliseconds; the wait is bounded.
  Inputs in;
  bool consistent = false;
  for (int attempt = 0; attempt < MAX_ATTEMPTS && !consistent; ++attempt) {
    const timeSource::Snapshot before = timeSource::snapshot();
    if (before.stepping) {
      delay(1);
      continue;
    }
    in.chipPlausible = timeState::chipDate(in.chipEpoch);
    in.rawNow = timeState::rawTime();
    const timeSource::Snapshot after = timeSource::snapshot();
    in.syncTrusted = before.trustedAt(in.rawNow);
    in.span = before.span;
    in.generation = before.generation;
    consistent = !after.stepping && before.generation == after.generation;
  }
  if (!consistent) {
    // A step stuck for 50 ms: stamp what the clock and the chip say now, untrusted, in the span of now.
    in = Inputs{};
    in.chipPlausible = timeState::chipDate(in.chipEpoch);
    in.rawNow = timeState::rawTime();
    in.span = timeSource::snapshot().span;
  }
  return stampFrom(in);
}

Route routeFor(const bool fromChip, const Tag& start, const uint32_t spanNow, const uint32_t generationNow,
               const bool checkPending) {
  if (checkPending) return Route::HOLD;
  if (fromChip) return Route::DIRECT;
  if (start.trusted && start.span == spanNow && start.generation == generationNow) return Route::DIRECT;
  return Route::HOLD;
}

namespace {
void copyText(char* out, const size_t capacity, const std::string* text) {
  if (text == nullptr) return;
  snprintf(out, capacity, "%s", text->c_str());
}

// A path longer than the store takes is held as empty, as the session log drops it: a cut path would name
// another file.
void copyPath(char* out, const size_t capacity, const std::string* text) {
  if (text == nullptr || text->size() >= capacity) return;
  copyText(out, capacity, text);
}
}  // namespace

Disposition flushSession(const Facts& facts) {
  const timeSource::Snapshot now = timeSource::snapshot();
  if (routeFor(facts.fromChip, facts.tag, now.span, now.generation, manualClock::checkPending()) == Route::DIRECT) {
    return Disposition::APPEND;
  }

  // About 580 B with the title and path: on the heap, off the loop task stack the reader exit and sleep share.
  auto record = makeUniqueNoThrow<heldSessions::Held>();
  if (!record) {
    LOG_ERR("RSH", "No memory to hold the session");
    return Disposition::DROPPED;
  }
  heldSessions::Held& held = *record;
  if (facts.logDocument == nullptr || !heldSessions::docFromHex(facts.logDocument->c_str(), held.logDoc)) {
    return Disposition::DROPPED;  // the session log refuses this id too
  }
  held.rawStart = facts.start;
  held.span = facts.tag.span;
  held.generation = facts.tag.generation;
  held.seconds = facts.seconds;
  held.rawEnd = facts.start + facts.seconds;
  held.pages = facts.pages;
  held.startBp = facts.startBp;
  held.endBp = facts.endBp;
  if (facts.pluginDocument != nullptr && heldSessions::docFromHex(facts.pluginDocument->c_str(), held.pluginDoc)) {
    held.hasPluginDoc = true;
  }
  int64_t offset = 0;
  uint32_t offsetGeneration = 0;
  // The offset is over the clock of the current step generation; a session stamped before a step does not share it.
  if (held.generation == 0 && now.generation == 0 && held.span == now.span &&
      manualClock::rawOffset(offset, offsetGeneration)) {
    // A chip start is a date, not a raw stamp: the offset is taken against the chip.
    int64_t chip = 0;
    if (facts.fromChip && timeState::chipEpoch(chip)) offset += timeState::rawTime() - chip;
    held.manualStart = std::max<int64_t>(held.rawStart + offset, 0);
    held.manualGeneration = offsetGeneration;
  }
  copyText(held.title, sizeof(held.title), facts.title);
  copyPath(held.path, sizeof(held.path), facts.path);

  const heldSessions::Added added = heldSessions::append(held);
  if (added == heldSessions::Added::FAILED || added == heldSessions::Added::REJECTED) return Disposition::DROPPED;
  // A step may already be in: the main loop dates what is held at its next pass.
  dating::requestBackground();
  return Disposition::HELD;
}

}  // namespace sessionStamp

#endif
