#pragma once

#if CROSSMX_READING_STATS

#include "StatsPull.h"
#include "network/WifiJoin.h"
#include "readingstats/dating/UploadDating.h"

class GfxRenderer;

namespace StatsNetSession {

// The Sync action of a statistics screen: manualSync::run without a book, with its rules for the task, the drawing
// and `stop`. `notice` receives the "Getting network time" and timeout lines for the caller to draw (null for none).
//
// Returns the state to show: why there is nothing to sync, without using Wi-Fi; the saved state after a cancel; FAILED
// when no network could be joined (nothing recorded then); else what the download ended with.
StatsPull::State refresh(GfxRenderer& renderer, dating::NoticeFn notice = nullptr, void* noticeContext = nullptr,
                         wifiJoin::StopFn stop = nullptr, void* stopContext = nullptr);

}  // namespace StatsNetSession

#endif
