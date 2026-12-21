#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// What a start of the device does, as pure rules.
namespace wakeRoute {

enum class Route : uint8_t {
  Boot,
  TimerCheck,  // check the battery and sleep again
};

// A power press during a timer wake turns it into a normal boot.
constexpr Route route(const bool timerWake, const bool powerPressed) {
  return timerWake && !powerPressed ? Route::TimerCheck : Route::Boot;
}

// The one rule for the panel probe. The probe resets the panel, which ends the panel's own sleep, so only a start
// that goes on to draw may run it.
constexpr bool probesPanel(const Route route) { return route == Route::Boot; }

}  // namespace wakeRoute

#endif
