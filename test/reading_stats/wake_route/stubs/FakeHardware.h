// What the sleep and wake code asked of the hardware, in order.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fake_hw {
inline std::vector<std::string> ops;
inline void op(const std::string& what) { ops.push_back(what); }
inline void op(const std::string& what, const int pin) { ops.push_back(what + " " + std::to_string(pin)); }

inline int resetReason = 0;
inline int wakeupCause = 0;
inline bool usb = false;
inline bool powerPressed = false;
inline unsigned long nowMs = 0;                 // millis(); delay() advances it
inline unsigned long powerReleasedAtMs = ~0UL;  // the press ends at this time
inline uint8_t deviceOverride = 1;              // NVS: 1 = X4, 2 = X3, 0 = probe
inline int verdict = 0;
}  // namespace fake_hw
