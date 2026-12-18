#pragma once

#if CROSSMX_READING_STATS

#include "StatsPull.h"

class GfxRenderer;

// The device side of a stats screen's Refresh (StatsPull::refresh does the requests).
namespace StatsNetSession {

// Joins a saved Wi-Fi network when none is up: the last one used first, then one other, at
// most 10 s each. Then runs StatsPull::refresh; on the C3 it holds the render lock and lends
// the framebuffer to the SyncRequest meanwhile, as the manual book sync does. Wi-Fi this
// call brought up is turned off again before it returns.
//
// Blocks for the join and every request; call it from the activity's loop. Draw the progress
// line first, draw nothing from the framebuffer until it returns, and redraw the whole screen
// afterwards: a loan returns the buffer white. Returns StatsPull::precheck()'s state without
// joining Wi-Fi when there is nothing to refresh, and FAILED when no network could be joined
// (nothing recorded then).
StatsPull::State refresh(GfxRenderer& renderer);

}  // namespace StatsNetSession

#endif
