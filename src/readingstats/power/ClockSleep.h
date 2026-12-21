#pragma once

#if CROSSMX_READING_STATS

#include <HalPowerManager.h>

// Connects the sleep policy (SleepPolicy.h) to the hardware. Beside the clock log it must not reach the SD card, the
// settings, an activity, a book, a session or a plugin event, because a timer wake runs it before any of them is ready.
namespace clockSleep {

// How the sleep that starts now treats the clock. Call it with Wi-Fi off, last before the sleep. It writes the clock
// log (ClockLog.h) unless Bluetooth is still on, and when the power can go in that sleep it saves the time after that
// (trustedtime::note()). With the policy off it reads and writes nothing and answers the cut of today.
HalPowerManager::ClockSleep plan(bool bluetoothOff);

// After a timer wake, once gpio.begin(false) ran. False: sleep again, plan() checks the battery. True: power is
// pressed, the panel is set up and gpio.getWakeupReason() answers PowerButton, so the boot goes on as usual.
bool timerWakeBoots();

}  // namespace clockSleep

#endif
