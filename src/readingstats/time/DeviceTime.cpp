#if CROSSMX_READING_STATS

#include "DeviceTime.h"

#include "TimeSource.h"
#include "TimeState.h"

namespace deviceTime {

bool forSystemClockBatch(int64_t& out) {
  // The record first: a step landing between the two reads must not pass off a pre-step time as trusted.
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  const int64_t raw = timeState::rawTime();
  out = snapshot.trustedAt(raw) ? raw : 0;
  return true;
}

}  // namespace deviceTime

#endif
