#if CROSSMX_READING_STATS

#include "LocalStats.h"

#include "StatsMath.h"
#include "time/TimeSource.h"

namespace localStats {

Clock clockNow() {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  return Clock{snapshot.span, snapshot.hasStep, snapshot.step.before, snapshot.step.after};
}

int64_t estimatedStart(const heldSessions::Held& held, const Clock& clock) {
  if (held.datedStart > 0) return held.datedStart;
  if (held.manualStart > 0) return held.manualStart;
  if (held.generation > 0) return held.rawStart;
  if (held.span == clock.span && clock.hasStep) return held.rawStart + (clock.stepAfter - clock.stepBefore);
  return StatsMath::localDay(held.rawStart, 0) != StatsMath::NO_DAY ? held.rawStart : 0;
}

bool addHeld(StatsCache::Summary& summary, const Clock& clock) {
  struct Context {
    StatsCache::Summary* summary;
    const Clock* clock;
  } context{&summary, &clock};
  return heldSessions::forEach(
      [](void* raw, const heldSessions::Held& held) {
        const auto& c = *static_cast<Context*>(raw);
        if (held.datedStart > 0) return true;
        const int64_t start = estimatedStart(held, *c.clock);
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
  // A manual time sets the day. Otherwise a chip with a date keeps its day, as the chip boards had it: time() can
  // differ from it.
  int64_t chip = 0;
  out.day = StatsMath::today(!info.manual && timeState::chipEpoch(chip) ? chip : info.knownNow);
  return out;
}

}  // namespace localStats

#endif
