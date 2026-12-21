#if CROSSMX_READING_STATS

#include "ClockPolicy.h"

#include <HalGPIO.h>

#if FREEINK_DEVICE_X4
#include "CrossPointSettings.h"
#endif

sleepPolicy::Board clockPolicy::board() {
  if (gpio.isConfirmedX4()) return sleepPolicy::Board::X4;
  return gpio.isXteinkDevice() && gpio.deviceIsX4() ? sleepPolicy::Board::Unsure : sleepPolicy::Board::Other;
}

#if FREEINK_DEVICE_X4
// A timer wake may ask before the settings file is read: the timer is armed only by a sleep with the setting on, the
// setting can only change while awake, and the default in memory is on.
bool clockPolicy::fromSettings() { return keepsClock(SETTINGS.keepClockInSleep != 0, board()); }
#endif

#endif
