// Host stub: the wake splash draws its icon through this target. The icon is not recorded.
#pragma once
#include <cstdint>

#include "GfxRenderer.h"
#include "components/icons/listIcons.h"

namespace freeink::ui {
struct Rect {
  int16_t x, y, width, height;
};
struct Bitmap {};
enum class BitmapMode { Center };
inline Bitmap bitmapFromIcon(const Icon&) { return {}; }
struct GfxRendererTarget {
  void bitmap(const Rect&, const Bitmap&, BitmapMode) {}
};
}  // namespace freeink::ui

inline freeink::ui::GfxRendererTarget makeUiTarget(const GfxRenderer&) { return {}; }
