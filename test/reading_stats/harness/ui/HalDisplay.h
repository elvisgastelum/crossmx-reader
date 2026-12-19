// Host stub for reading-stats UI header tests. Shadows lib/hal/HalDisplay.h, which
// pulls in Arduino and the display driver. It keeps the names the real GfxRenderer.h
// uses; no member is defined, so calling one fails to link.
#pragma once

#include <GrayscaleCapabilities.h>

#include <cstdint>

class HalDisplay {
 public:
  using GrayscaleMode = freeink::GrayscaleMode;
  using GrayscaleCapabilities = freeink::GrayscaleCapabilities;
  using GrayscaleBase = freeink::GrayscaleBase;
  using GrayscaleEncoding = freeink::GrayscaleEncoding;

  enum RefreshMode { FULL_REFRESH, HALF_REFRESH, FAST_REFRESH };

  // X4 panel values from FreeInkDisplay.h; X3 sizes are not modelled.
  static constexpr uint16_t DISPLAY_WIDTH = 800;
  static constexpr uint16_t DISPLAY_HEIGHT = 480;
  static constexpr uint16_t DISPLAY_WIDTH_BYTES = DISPLAY_WIDTH / 8;
  static constexpr uint32_t BUFFER_SIZE = DISPLAY_WIDTH_BYTES * DISPLAY_HEIGHT;
};
