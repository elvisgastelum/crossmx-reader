#pragma once

#if CROSSMX_READING_STATS

#include <HalPowerManager.h>

class GfxRenderer;

// Connects the sleep policy (SleepPolicy.h) to the hardware. A timer wake runs it before setup() has loaded anything,
// so it uses only the clock log, the saved Wi-Fi networks and the Automatic Sync setting. What else the sync of such a
// wake needs is loaded by silentWakeSync::run() (SilentWakeSync.h).
namespace clockSleep {

// How the sleep that starts now treats the clock. Call it with Wi-Fi off, last before the sleep. It writes the clock
// log (ClockLog.h) unless Bluetooth is still on, and when the power can go in that sleep it saves the time after that
// (trustedtime::note()). With the policy off it reads and writes nothing and answers the cut of today.
HalPowerManager::ClockSleep plan(bool bluetoothOff);

// After a silent start (silentSync::begin()), once gpio.begin(false) ran. It reads the battery before any
// radio, and when a sync is due over a saved network, with Automatic Sync on, it runs silentWakeSync::run() (the only
// Wi-Fi of a silent wake; no step starts later than silentSync::RADIO_MS from the wake). False: sleep again, plan()
// uses that battery reading. True: power is pressed, also during the sync, the panel is set up and
// gpio.getWakeupReason() answers PowerButton, so the boot goes on as usual.
bool timerWakeBoots(GfxRenderer& renderer);

}  // namespace clockSleep

#endif
