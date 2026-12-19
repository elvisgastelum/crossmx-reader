#pragma once

#if CROSSMX_READING_STATS

#include <Logging.h>

#include <cstdint>

#include "StatsPull.h"
#include "StatsUploader.h"
#include "readingstats/dating/UploadDating.h"

class GfxRenderer;
class SyncRequest;

// The device side of a stats screen's Refresh and of the manual book sync's stats download
// (StatsPull::refresh does the requests).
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
//
// Once the network is up and before the framebuffer is lent, it gets network time when held
// sessions need it (up to 10 s), dates and appends them, so the upload sends them. `notice`
// receives the "Getting network time" and timeout lines for the caller to draw (null for none).
StatsPull::State refresh(GfxRenderer& renderer, dating::NoticeFn notice = nullptr, void* noticeContext = nullptr);

// Marks a manual book sync (KOReaderSyncActivity::performSync) for afterSessions. Hold it
// around syncEngine::pull, on the task that calls pull. Not thread-safe: sleep sync and the
// manual sync run on the same loop task, never at the same time.
class ManualSyncScope {
 public:
  ManualSyncScope() { depth++; }
  ~ManualSyncScope() { depth--; }
  ManualSyncScope(const ManualSyncScope&) = delete;
  ManualSyncScope& operator=(const ManualSyncScope&) = delete;
  static bool active() { return depth > 0; }

 private:
  static inline uint8_t depth = 0;
};

// The sync hook in syncExtensions, after readingSessionLog::upload once the extensions probe
// offered them. Uploads the stats snapshots; inside a ManualSyncScope it then runs
// StatsPull::refresh on the same sync, so a manual sync also downloads the stats. Sleep sync
// and every other caller only upload. The refresh repeats the probe GET and finds nothing
// left to upload. On the C3 the caller already holds the FrameBufferLoan that sync lives in.
inline void afterSessions(SyncRequest& sync) {
  StatsUploader::uploadAfterSessions(sync);
  if (!ManualSyncScope::active()) return;
  [[maybe_unused]] const StatsPull::State state = StatsPull::refresh(sync);
  LOG_INF("RSN", "Manual sync refresh: state=%d", static_cast<int>(state));
}

}  // namespace StatsNetSession

#endif
