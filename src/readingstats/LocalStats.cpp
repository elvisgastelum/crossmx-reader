#if CROSSMX_READING_STATS

#include "LocalStats.h"

#include <Memory.h>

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

bool addHeld(StatsCache::Summary& summary, const Clock& clock) {
  std::unique_ptr<stepLog::Corrections> corrections;
  if (clockPolicy::keepsClock()) {
    corrections = makeUniqueNoThrow<stepLog::Corrections>();
    // Without them the sessions still show, at their uncorrected starts.
    if (corrections && !stepLog::load(*corrections)) corrections.reset();
  }
  struct Context {
    StatsCache::Summary* summary;
    const Clock* clock;
    const stepLog::Corrections* corrections;
  } context{&summary, &clock, corrections.get()};
  return heldSessions::forEach(
      [](void* raw, const heldSessions::Held& held) {
        const auto& c = *static_cast<Context*>(raw);
        if (held.datedStart > 0) return true;
        const int64_t start = estimatedStart(held, *c.clock, c.corrections);
        const int16_t offset = start > 0 ? StatsMath::utcOffsetMinutesAt(start) : 0;
        StatsCache::addOverlay(*c.summary, start, held.seconds, offset, true, held.pages);
        return true;
      },
      &context);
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
