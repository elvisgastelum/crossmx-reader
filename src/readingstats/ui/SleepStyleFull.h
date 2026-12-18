#pragma once

#if CROSSMX_READING_STATS
class GfxRenderer;

namespace readingstats {

// Draws the Full stats sleep page into the framebuffer in portrait; the caller
// shows it. False, leaving the framebuffer as it was, when the stats cannot be
// read or memory is short: the caller then draws the upstream sleep screen.
bool drawSleepStyleFull(GfxRenderer& renderer);

}  // namespace readingstats
#endif
