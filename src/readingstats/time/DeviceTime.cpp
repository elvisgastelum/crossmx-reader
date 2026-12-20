#if CROSSMX_READING_STATS

#include "DeviceTime.h"

#include "TimeSource.h"
#include "TimeState.h"

namespace deviceTime {

bool forSystemClockBatch(int64_t& out) {
  out = timeSource::snapshot().trusted ? timeState::rawTime() : 0;
  return true;
}

}  // namespace deviceTime

#endif
