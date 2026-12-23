#pragma once

#if CROSSMX_READING_STATS

class GfxRenderer;

namespace readingstats {

class SyncSplashModel;

// Draws the "Syncing device" page into the framebuffer, for a portrait screen: logo, title, lines and footer.
void drawSyncSplash(const GfxRenderer& renderer, const SyncSplashModel& model);

}  // namespace readingstats

#endif
