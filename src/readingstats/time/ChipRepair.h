#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// Writes the clock chip when network time arrives and the chip holds no plausible date, so a board with
// an unset or reset chip (X4 Pro after its coin cell ran out) gets a date without the user opening Sync
// clock now. HalClock has no lock and keeps a read cache, so the write runs on the main task only, from
// the main loop after it sees a new step generation; never in the SNTP override, which runs on the SNTP
// task. It uses HalClock::setUtc, not syncFromNTP: no 5 s block, no SNTP restart. clockHasBeenSynced is
// left as it is.
namespace chipRepair {

// Main loop. Does nothing on boards without a chip, while SNTP has not set the clock, mid-step, or when
// the generation was already handled. While a manual clock check is pending it waits, without using up the
// generation. After the check it writes the chip on each new generation until it succeeds, then drops the manual
// record (manualClock::chipWritten); a plausible chip with no such record is never written. Returns true when it
// wrote the chip.
bool poll();

namespace detail {
void reset();  // exposed so a host test can start from boot
}  // namespace detail

}  // namespace chipRepair

#endif
