#if CROSSMX_READING_STATS

#include "LocalStats.h"

#include <Memory.h>

#include <algorithm>

#include "StatsMath.h"
#include "time/ClockPolicy.h"
#include "time/StepLog.h"
#include "time/TimeSource.h"

namespace localStats {

Clock clockNow() {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  return Clock{snapshot.span, snapshot.hasStep, snapshot.step.before, snapshot.step.after};
}

int64_t estimatedStart(const heldSessions::Held& held, const Clock& clock, const stepLog::Corrections* corrections) {
  if (held.datedStart > 0) return held.datedStart;
  if (held.manualStart > 0) return held.manualStart;
  if (const timeSource::Correction* step = corrections ? corrections->find(held.span, held.generation) : nullptr) {
    return stepLog::correctedStart(*step, held.rawStart);
  }
  if (held.generation > 0) return held.rawStart;
  if (held.span == clock.span && clock.hasStep) return held.rawStart + (clock.stepAfter - clock.stepBefore);
  return StatsMath::localDay(held.rawStart, 0) != StatsMath::NO_DAY ? held.rawStart : 0;
}

namespace {

// Calls visit(held, start, offset) for every held session without a dated start; start is 0 when none can be estimated.
template <typename Visit>
bool forEachUndated(const Clock& clock, Visit visit) {
  std::unique_ptr<stepLog::Corrections> corrections;
  if (clockPolicy::keepsClock()) {
    corrections = makeUniqueNoThrow<stepLog::Corrections>();
    // Without them the sessions still show, at their uncorrected starts.
    if (corrections && !stepLog::load(*corrections)) corrections.reset();
  }
  struct Context {
    Visit* visit;
    const Clock* clock;
    const stepLog::Corrections* corrections;
  } context{&visit, &clock, corrections.get()};
  return heldSessions::forEach(
      [](void* raw, const heldSessions::Held& held) {
        const auto& c = *static_cast<Context*>(raw);
        if (held.datedStart > 0) return true;
        const int64_t start = estimatedStart(held, *c.clock, c.corrections);
        (*c.visit)(held, start, start > 0 ? StatsMath::utcOffsetMinutesAt(start) : int16_t{0});
        return true;
      },
      &context);
}

}  // namespace

bool addHeld(StatsCache::Summary& summary, const Clock& clock) {
  return forEachUndated(clock, [&summary](const heldSessions::Held& held, const int64_t start, const int16_t offset) {
    StatsCache::addOverlay(summary, start, held.seconds, offset, true, held.pages);
  });
}

int32_t oldestUndatedDay(const Clock& clock) {
  int32_t oldest = StatsMath::NO_DAY;
  (void)forEachUndated(clock, [&oldest](const heldSessions::Held&, const int64_t start, const int16_t offset) {
    const int32_t day = std::max<int32_t>(0, StatsMath::localDay(start, offset));
    if (oldest == StatsMath::NO_DAY || day < oldest) oldest = day;
  });
  return oldest;
}

bool load(StatsCache::Summary& out) {
  if (!StatsCache::load(out)) return false;
  (void)addHeld(out, clockNow());
  return true;
}

Today today() {
  const timeState::Info info = timeState::now();
  Today out;
  out.state = info.state;
  if (info.state == timeState::State::NeverSynced) return out;
  // The day of the date epoch: the manual time, else a chip that counts as a date, else the known time.
  int64_t epoch = 0;
  if (timeState::dateEpoch(epoch)) out.day = StatsMath::today(epoch);
  return out;
}

}  // namespace localStats

#endif
