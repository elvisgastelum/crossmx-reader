#if CROSSMX_READING_STATS
#include "ClockSync.h"

#include <GfxRenderer.h>

#include <cstdio>

#include "CrossPointSettings.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/dating/UploadDating.h"
#include "readingstats/time/NetworkTime.h"
#include "util/PluginEvents.h"

namespace clockSync {

bool runWithoutChip(GfxRenderer& renderer, char* timeBuf, const size_t timeBufSize) {
  // Without a chip, syncFromNTP() always fails: a fresh SNTP answer sets the system clock instead, then the
  // sessions held for a date are dated. clockHasBeenSynced only gates the chip sync, so it stays as is. On a chip
  // board with a manual record, chipRepair::poll writes the chip after CHECKED is stored.
  if (networkTime::waitForNewStep() == networkTime::Wait::TIMED_OUT) return false;
  if (dating::dateAndPublish().announced > 0) pluginevents::drain(&renderer);
  char buf[clockDisplay::TEXT_SIZE];
  if (clockDisplay::formatTime(buf, sizeof(buf), SETTINGS.clockFormat == 1)) {
    snprintf(timeBuf, timeBufSize, "%s", buf);
  }
  return true;
}

}  // namespace clockSync

#endif
