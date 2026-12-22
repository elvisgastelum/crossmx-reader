#if CROSSMX_READING_STATS

#include "ClockStep.h"

#include <HalClock.h>
#include <Logging.h>

#include <algorithm>
#include <cstdint>
#include <ctime>

#include "AutomaticSync.h"
#include "CrossPointSettings.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/TimeState.h"

namespace {

using syncProcess::Status;

// A chip that lost its power, or that a manual setting marks as wrong, holds no date, whatever the setting says.
bool chipTimeSet() {
  int64_t chip = 0;
  return SETTINGS.clockHasBeenSynced && timeState::chipDate(chip);
}

// Without this the step would run in every sync of a chip board. While a manual setting waits for its check only
// chipRepair may write the chip; a later run then sets it here.
void setChip() {
  if (!halClock.isAvailable() || !manualClock::chipSyncAllowed()) return;
  if (!halClock.setUtc(static_cast<time_t>(timeState::rawTime()))) {
    LOG_ERR("SYNC", "Clock chip not set, the next sync tries again");
    return;
  }
  if (SETTINGS.clockHasBeenSynced) return;
  SETTINGS.clockHasBeenSynced = 1;
  SETTINGS.saveToFile();
}

syncProcess::StepResult waitForTime(void*, const syncProcess::StepInput& input) {
  const uint32_t waitMs = input.limitMs == 0 ? networkTime::WAIT_MS : std::min(networkTime::WAIT_MS, input.limitMs);
  if (networkTime::waitForNewStep(waitMs, input.stop, input.stopContext) != networkTime::Wait::ARRIVED) {
    return {Status::UNFINISHED};
  }
  setChip();
  return {Status::DONE};
}

}  // namespace

syncProcess::Step clockStep::make(syncProcess::Context& context) {
  context.clockChip = halClock.isAvailable();
  context.timeSet = context.clockChip && chipTimeSet();
  if (!automaticSync::allowsWifi(context.trigger)) return {};
  return {waitForTime, nullptr, syncProcess::NEED_WIFI | syncProcess::NEED_NO_TIME};
}

#endif
