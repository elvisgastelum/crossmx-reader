#pragma once

#include <Arduino.h>
#include <BatteryMonitor.h>
#include <InputManager.h>
#include <Logging.h>
#include <freertos/semphr.h>

#include <cassert>

#include "HalGPIO.h"

class HalPowerManager;
extern HalPowerManager powerManager;  // Singleton

class HalPowerManager {
  int normalFreq = 0;  // MHz
  bool isLowPower = false;

  mutable int _batteryCachedPercent = 0;         // Last read battery percentage (0-100)
  mutable unsigned long _batteryLastPollMs = 0;  // Timestamp of last battery read in milliseconds

  enum LockMode { None, NormalSpeed };
  LockMode currentLockMode = None;
  SemaphoreHandle_t modeMutex = nullptr;  // Protect access to currentLockMode

 public:
#if BOARD_HAS_PSRAM
  static constexpr int LOW_POWER_FREQ = 80;  // MHz
#else
  static constexpr int LOW_POWER_FREQ = 10;  // MHz
#endif
  static constexpr unsigned long IDLE_POWER_SAVING_MS = 3000;  // ms
  static constexpr unsigned long BATTERY_POLL_MS = 1500;       // ms

  void begin();

  // Control CPU frequency for power saving
  void setPowerSaving(bool enabled);

  // How a sleep treats the clock. The default is the battery cut: on the Xteink C3 boards GPIO13 goes low and
  // no timer is armed. Only a confirmed X4 (HalGPIO::isConfirmedX4()) honors anything else.
  struct ClockSleep {
    bool keepClock = false;     // park the panel and SD pins, because their power stays on
    bool holdLatch = false;     // with keepClock: keep GPIO13 high, so the battery feeds the sleep
    uint32_t timerSeconds = 0;  // with keepClock: also wake after this time; 0: no timer
  };

  // Setup wake up GPIO and enter deep sleep
  // Should be called inside main loop() to handle the currentLockMode
  // wakeOnHeldButton: arm the wake without waiting for the power button's
  // release, so a press that is still down wakes the device straight back up
  // through the normal power-button wake path.
  void startDeepSleep(HalGPIO& gpio, bool wakeOnHeldButton = false) const;

  // Right before startDeepSleep(), after the last use of the panel and the SD card: holds the pins and arms the
  // timer that clockSleep asks for. Without this call every sleep is the battery cut.
  static void prepareClockSleep(const HalGPIO& gpio, const ClockSleep& clockSleep);

  // The pads a keepClock sleep holds stay held after the wake reset. Both calls do nothing when the last sleep
  // held none.
  // First thing in setup(), before BoardConfig::holdPowerRails(): drives GPIO13 high, then releases its hold.
  static void restoreLatch();
  // Before the panel or the SD card is used. withPanel false leaves the panel deselected and out of reset.
  static void releaseParkedPins(bool withPanel = true);

#if FREEINK_DEVICE_PICCO
  // While USB powers the device, light-sleep instead of deep sleep (deep sleep
  // cannot observe the charger), calling onStatus whenever the charging state
  // or percentage changes. Returns true when the power button ended the hold,
  // false when USB went away or was never present.
  bool holdWhileUsbPowered(HalGPIO& gpio, void (*onStatus)(bool charging, uint16_t percent)) const;
#endif

  // Get battery percentage (range 0-100)
  uint16_t getBatteryPercentage() const;

  // One fresh reading. False when the battery cannot be read, which
  // getBatteryPercentage() reports as its last value or 0.
  bool readBatteryPercentage(uint16_t& percent) const;

  // Battery level in 1% steps, from the median of several voltage readings. False when the
  // voltage cannot be read (0 mV): the level is unknown and `percent` is left unchanged.
  // Uses the SDK's standard Li-ion curve, so only for boards with that cell, such as the X4.
  // `millivolts` gets the voltage the level comes from.
  bool readBatteryLevel(uint8_t& percent, uint16_t* millivolts = nullptr) const;

  // RAII helper class to manage power saving locks
  // Usage: create an instance of Lock in a scope to disable power saving, for example when running a task that needs
  // full performance. When the Lock instance is destroyed (goes out of scope), power saving will be re-enabled.
  class Lock {
    friend class HalPowerManager;
    bool valid = false;

   public:
    explicit Lock();
    ~Lock();

    // Non-copyable and non-movable
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    Lock(Lock&&) = delete;
    Lock& operator=(Lock&&) = delete;
  };
};
