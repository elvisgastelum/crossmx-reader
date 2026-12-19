#if CROSSMX_READING_STATS

#include "DeviceTime.h"

#include "TimeSource.h"
#include "TimeState.h"

namespace deviceTime {

bool rawInTrustedSpan(int64_t& out) {
  if (!timeSource::snapshot().trusted) return false;
  out = timeState::rawTime();
  return true;
}

}  // namespace deviceTime

#endif
