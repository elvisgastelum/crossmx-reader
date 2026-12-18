#pragma once

#if CROSSMX_READING_STATS
#include <functional>

class GfxRenderer;

namespace readingstats {

// Draws the Full stats sleep page into the framebuffer in portrait; the caller
// shows it. cleanScreen runs once the stats are read, before drawing: it shows
// a white screen so the previous page does not ghost through. False, before
// cleanScreen and with the framebuffer as it was, when the stats cannot be read
// or memory is short: the caller then draws the upstream sleep screen.
bool drawSleepStyleFull(GfxRenderer& renderer, const std::function<void()>& cleanScreen);

}  // namespace readingstats
#endif
