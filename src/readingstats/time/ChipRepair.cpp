#if CROSSMX_READING_STATS

#include "ChipRepair.h"

#include <HalClock.h>
#include <Logging.h>

#include <ctime>

#include "ManualClock.h"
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
  if (manualClock::checkPending()) return false;  // the check has not run yet: try again next loop
  handledGeneration = snapshot.generation;

  if (!halClock.isAvailable()) return false;
  if (manualClock::chipWriteDue()) {  // a checked manual setting: the chip gets network time, then the record goes
    const bool written = halClock.setUtc(static_cast<time_t>(timeState::rawTime()));
    if (written) {
      manualClock::chipWritten();
    } else {
      LOG_ERR("CHIP", "Chip write of a checked manual setting failed");
    }
    return written;
  }
  int64_t chip = 0;
  if (timeState::chipEpoch(chip)) return false;
  return halClock.setUtc(static_cast<time_t>(timeState::rawTime()));
}

namespace detail {
void reset() { handledGeneration = UINT32_MAX; }
}  // namespace detail

}  // namespace chipRepair

#endif
