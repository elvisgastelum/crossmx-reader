// Host stub: a scripted device verdict; records the panel probe, which resets the panel on the device.
#pragma once
#include <cstdint>

#include "FakeHardware.h"
namespace freeink {
enum class XteinkVerdict { Inconclusive, X4Confirmed, X3Confirmed };
inline XteinkVerdict detectXteinkVerdict(uint8_t*, uint8_t*) { return static_cast<XteinkVerdict>(fake_hw::verdict); }
inline void applyXteinkDisplayController() { fake_hw::op("probe"); }
}  // namespace freeink
