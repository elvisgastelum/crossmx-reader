#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// How long ago the last sync was, for the splash rule (SplashRule.h). The start time is a small file on the SD card,
// because RTC memory does not survive the sleep of every board. It is read from the clock that runs through sleep: the
// clock chip, or the system clock while clockPolicy::keepsClock() is on. A board with neither writes no file.
//
// Main task only, with the SD card mounted and after timeSource::begin().
namespace syncAge {

constexpr char PATH[] = "/.crosspoint/sync_age.bin";
constexpr uint8_t VERSION = 1;

// Counts from now: after a complete run of syncProcess::run(), and when a splash starts and when its sync ends, so a
// device without a network does not wait for one at every wake. Without a time from that clock it writes nothing.
void restart();

// sleepPolicy::NEVER when it is not known: no file, no such clock, the clock was set back, or, without a chip, the
// power was cut since.
uint32_t seconds();

}  // namespace syncAge

#endif
