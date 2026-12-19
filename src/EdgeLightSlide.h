#pragma once

#include <cstdint>

#include "EdgeSlide.h"
#include "LightSettingsSave.h"

struct EdgeLightLevel {
  uint8_t percent;
  bool on;
};

namespace edge_light_slide_detail {
constexpr int clampPercent(const int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }
}  // namespace edge_light_slide_detail

// Warmth for a slide: start plus the signed delta, clamped to 0..100.
constexpr uint8_t edgeSlideWarmth(const int start, const int deltaPercent) {
  return static_cast<uint8_t>(edge_light_slide_detail::clampPercent(start + deltaPercent));
}

// Brightness for a slide. With canTurnOff, reaching 0 turns the light off and
// keeps lastLit as the level to restore; otherwise it stops at the floor.
constexpr EdgeLightLevel edgeSlideBrightness(const int start, const int deltaPercent, const uint8_t lastLit,
                                             const bool canTurnOff) {
  const int target = edge_light_slide_detail::clampPercent(start + deltaPercent);
  if (target > 0) return {static_cast<uint8_t>(target), true};
  if (canTurnOff) return {lastLit, false};
  return {LIGHT_MIN_BRIGHTNESS, true};
}

// Applies the claimed slide to the light and saves it once when it ends.
// Call every loop with the tracker state; it notices the end even if the lift
// frame itself was missed. canSave is false while another owner holds the SD
// card; the slide then ends unsaved. Defined only on touch + frontlight builds.
void updateEdgeLightSlide(EdgeSlideEdge edge, int deltaPercent, bool lifted, bool canSave);
