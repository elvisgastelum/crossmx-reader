// Host stub: the USB state the splash start reads.
#pragma once

namespace fake_gpio {
inline bool usb = false;
}  // namespace fake_gpio

class HalGPIO {
 public:
  bool isUsbConnected() const { return fake_gpio::usb; }
};
inline HalGPIO gpio;
