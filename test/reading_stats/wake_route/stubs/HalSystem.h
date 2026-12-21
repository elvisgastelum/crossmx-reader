// Host stub: records the crash report check. Nothing else of HalSystem is used.
#pragma once
#include "FakeHardware.h"

namespace HalSystem {
inline void checkPanic() { fake_hw::op("check panic"); }
}  // namespace HalSystem
