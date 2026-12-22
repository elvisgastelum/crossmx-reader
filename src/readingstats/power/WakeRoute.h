#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// What a start of the device does, as pure rules.
namespace wakeRoute {

enum class Route : uint8_t {
  Boot,
  TimerCheck,  // check the battery, maybe run the silent sync, and sleep again
};

// A start nobody asked for: the sleep timer, or the restart after a crash in a silent wake (it must sleep again).
constexpr bool silentStart(const bool timerWake, const bool silentWakeRan, const bool crashRestart) {
  return timerWake || (silentWakeRan && crashRestart);
}

// A power press during a silent start turns it into a normal boot.
constexpr Route route(const bool silent, const bool powerPressed) {
  return silent && !powerPressed ? Route::TimerCheck : Route::Boot;
}

// The one rule for the panel probe. The probe resets the panel, which ends the panel's own sleep, so only a start
// that goes on to draw may run it.
constexpr bool probesPanel(const Route route) { return route == Route::Boot; }

}  // namespace wakeRoute

#endif
