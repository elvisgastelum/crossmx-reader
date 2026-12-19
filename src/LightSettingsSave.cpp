#include "LightSettingsSave.h"

#include <HalFrontlight.h>

#include "CrossPointSettings.h"

void saveLightSettings(const uint8_t brightness, const uint8_t warmth, const std::optional<bool> on) {
  if (!Frontlight.present()) return;
  const LightSettingsSave decision = decideLightSettingsSave(
      {SETTINGS.frontlightBrightness, SETTINGS.frontlightWarmth, SETTINGS.frontlightOn}, brightness, warmth, on);
  if (!decision.save) return;
  SETTINGS.frontlightBrightness = decision.write.brightness;
  SETTINGS.frontlightWarmth = decision.write.warmth;
  SETTINGS.frontlightOn = decision.write.on;
  SETTINGS.saveToFile();
}
