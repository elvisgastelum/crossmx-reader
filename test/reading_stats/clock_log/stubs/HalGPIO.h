// Host stub: a scripted wake reason, and the chip temperature that Arduino.h declares on the device.
#pragma once
inline float temperatureRead() { return 25.0f; }

class HalGPIO {
 public:
  enum class WakeupReason { PowerButton, AfterFlash, AfterUSBPower, Other, Timer };
  WakeupReason reason = WakeupReason::PowerButton;
  WakeupReason getWakeupReason() const { return reason; }
};
inline HalGPIO gpio;
