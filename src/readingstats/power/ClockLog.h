#pragma once

#if CROSSMX_READING_STATS

#include "DriftLog.h"

// Fills the clock log (DriftLog.h): a line for every sleep, every wake and every sync made while awake. The lines
// of one wake are written together when the next sleep starts. Callers ask only when the clock keeps running in
// sleep. Lines not written yet live in RTC memory, so they survive a restart; a power loss ends them.
namespace clockLog {

// On a normal boot, after timeSource::begin(): notes the wake when a sleep of this power-on just ended. It reads
// the battery, so before any radio starts, and touches no SD card. A silent wake calls it too, before its sync.
void wake();

// Last before the sleep, with Wi-Fi off. `reading` holds the battery values; the rest is filled in here. When
// wake() did not run (a timer wake) it notes the wake too. The SD card must be mounted. With Bluetooth still on
// nothing is written: the lines wait for the next sleep.
void sleep(driftLog::Reading reading, bool bluetoothOff);

}  // namespace clockLog

#endif
