#if CROSSMX_READING_STATS

#include "ManualClock.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace manualClock {

Set set(const int64_t utc) {
  uint32_t generation = 0;
  const Set stored = store(utc, generation);
  if (stored != Set::SET) return stored;
  int64_t offset = 0;
  uint32_t current = 0;
  if (!rawOffset(offset, current)) return Set::REJECTED;
  const int64_t rawNow = timeState::rawTime();
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  const dating::Inputs asStep{true, snapshot.span, rawNow, rawNow + offset, snapshot.generation};
  return dating::applyManual(asStep, generation) ? Set::SET : Set::HELD_FAILED;
}

}  // namespace manualClock

#endif
