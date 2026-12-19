#if CROSSMX_READING_STATS

#include "ChipRepair.h"

#include <HalClock.h>

#include <ctime>

#include "TimeSource.h"
#include "TimeState.h"

namespace chipRepair {

namespace {
uint32_t handledGeneration = UINT32_MAX;  // the step generation already checked; none at boot
}  // namespace

bool poll() {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (!snapshot.trusted || snapshot.stepping) return false;
  if (snapshot.generation == handledGeneration) return false;
  handledGeneration = snapshot.generation;

  if (!halClock.isAvailable()) return false;
  int64_t chip = 0;
  if (timeState::chipEpoch(chip)) return false;
  return halClock.setUtc(static_cast<time_t>(timeState::rawTime()));
}

namespace detail {
void reset() { handledGeneration = UINT32_MAX; }
}  // namespace detail

}  // namespace chipRepair

#endif
