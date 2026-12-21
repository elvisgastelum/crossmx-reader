#pragma once

#if CROSSMX_READING_STATS

#include <HalPowerManager.h>

// Connects the sleep policy (SleepPolicy.h) to the hardware. It must not reach the SD card, the settings, an
// activity, a book, a session or a plugin event, because a timer wake runs it before any of them is ready.
namespace clockSleep {

// How the sleep that starts now treats the clock. Call it with the radios off, last before the sleep. When the
// power can go in that sleep, the time is saved first (trustedtime::note()). With the policy off it reads and
// writes nothing and answers the cut of today.
HalPowerManager::ClockSleep plan();

// After a timer wake, once gpio.begin(false) ran. False: sleep again, plan() checks the battery. True: power is
// pressed, the panel is set up and gpio.getWakeupReason() answers PowerButton, so the boot goes on as usual.
bool timerWakeBoots();

}  // namespace clockSleep

#endif
