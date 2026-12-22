#pragma once

#if CROSSMX_READING_STATS

#include <optional>

#include "SyncProcess.h"

class GfxRenderer;

// The sync of a timer wake: the shared process with the silent-wake trigger, so clock, statistics up, the newest
// position of the last open book, statistics down, all within silentSync::RADIO_MS of the wake. No screen: the book
// step is wakeSync::fetchStep, and the position it keeps is for wakeSync::applyKept at a later user wake (the
// "Syncing device" page calls it; SV2-28 adds the book open).
//
// A timer wake runs it before setup() has loaded anything, so it loads the sync account, the settings (for the time
// zone) and the last open book itself. A normal boot that follows a power press loads them again.
namespace silentWakeSync {

// Starts no run, and so no Wi-Fi, when Automatic Sync is off: the result is empty then.
//
// `renderer` is not started and stays so. The statistics steps lock it and try to borrow its framebuffer, which does
// not exist yet; on the C3 the requests use a heap block of SyncRequest::BUFFER_SIZE instead, freed before this
// returns. Without the memory for it both statistics steps are skipped (NO_RENDERER) and the other steps run.
//
// Held sessions are dated as in any other run. Their plugin events are only queued; the next drain delivers them.
//
// Main task only, with the SD card mounted and the saved networks loaded.
std::optional<syncProcess::Report> run(GfxRenderer& renderer, wifiJoin::StopFn stop, void* stopContext);

}  // namespace silentWakeSync

#endif
