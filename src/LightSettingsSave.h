#pragma once

#include <cstdint>
#include <optional>

// The dimmest stored level. Off is a separate flag, never brightness 0.
constexpr uint8_t LIGHT_MIN_BRIGHTNESS = 1;

struct LightSettings {
  uint8_t brightness;
  uint8_t warmth;
  uint8_t on;  // Stored flag, compared as the raw byte.
};

struct LightSettingsSave {
  bool save;
  LightSettings write;
};

// Stored brightness never drops below LIGHT_MIN_BRIGHTNESS; off is on = 0 with brightness kept.
// An empty `on` leaves the stored flag untouched.
constexpr LightSettingsSave decideLightSettingsSave(const LightSettings& stored, uint8_t brightness, uint8_t warmth,
                                                    std::optional<bool> on) {
  if (brightness < LIGHT_MIN_BRIGHTNESS) brightness = LIGHT_MIN_BRIGHTNESS;
  const uint8_t newOn = on.has_value() ? (*on ? 1 : 0) : stored.on;
  const bool save = stored.brightness != brightness || stored.warmth != warmth || stored.on != newOn;
  if (!save) return {false, stored};
  return {true, {brightness, warmth, newOn}};
}

// Applies decideLightSettingsSave to SETTINGS and saves once when it changed.
// Does nothing on boards without a frontlight.
void saveLightSettings(uint8_t brightness, uint8_t warmth, std::optional<bool> on);
