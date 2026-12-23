#pragma once

#if CROSSMX_READING_STATS

#include "StatsPull.h"
#include "StatsSyncClient.h"
#include "SyncProcess.h"

class GfxRenderer;

// The two statistics steps of the shared sync process. Up sends the new reading sessions and the changed counter
// snapshots; down fetches the server figures into the StatsPull cache, then the titles finished books still
// miss (ProgressTitles.h). Neither needs an open book: the server is
// probed with the newest book of the session log.
//
// A server without the statistics (stock KOSync), no account and an empty session log are SKIPPED, never FAILED. What
// the settings and the log already show is SKIPPED without a network too; the 404 of a server needs one.
//   NO_ACCOUNT      no sync account is set
//   UNSUPPORTED     a KOSync server, or the server answered 404
//   NOTHING_TO_DO   the session log is empty (StatsPull::State::NO_SESSIONS)
//
// The step's limit and stop end a request under way, with the exceptions SyncDeadline::send() names; each request also
// gets at most SyncDeadline::REQUEST_LIMIT_MS. What the server acknowledged before that stays acknowledged and the rest
// is sent by the next run. A cut upload is recorded as failed (UploadState::Result), like one that timed out.
namespace statsSteps {

// One per run: make a new one each time, and keep it alive until syncProcess::run() returns.
struct Context {
  // The C3 lends its framebuffer to the requests, and it comes back white. Other chips do not use it.
  GfxRenderer* renderer = nullptr;
  StatsSyncClient::Mode mode = StatsSyncClient::Mode::SLEEP;
  // What the probe of the up step answered, so the down step does not send it again.
  StatsPull::State offer = StatsPull::State::NEVER_SYNCED;
  // What the download of the down step ended with; NEVER_SYNCED when it did not run.
  StatsPull::State downloaded = StatsPull::State::NEVER_SYNCED;
  // Why there is nothing to do, found by up() or down().
  StatsPull::State gate = StatsPull::State::OK;
};

// Only the user's own sync asks again for an endpoint the server did not have.
constexpr Context contextFor(const syncProcess::Trigger trigger, GfxRenderer* renderer) {
  return {renderer,
          trigger == syncProcess::Trigger::MANUAL ? StatsSyncClient::Mode::REFRESH : StatsSyncClient::Mode::SLEEP};
}

// Call them just before syncProcess::run(), with the SD card mounted and the sync account loaded: with nothing to do
// the step needs no Wi-Fi, so it never makes the run join.
syncProcess::Step up(Context& context);
syncProcess::Step down(Context& context);

// The splash shows one line for both steps. It is hidden when both were skipped, for any reason, and already before
// down ends once up found that this account has nothing to sync.
constexpr bool lineHidden(const syncProcess::Report& report) {
  const syncProcess::StepResult& up = report[syncProcess::StepId::STATS_UP];
  const syncProcess::StepResult& down = report[syncProcess::StepId::STATS_DOWN];
  if (up.status != syncProcess::Status::SKIPPED) return false;
  const bool nothingToSync = up.skip == syncProcess::Skip::NO_ACCOUNT || up.skip == syncProcess::Skip::UNSUPPORTED ||
                             up.skip == syncProcess::Skip::NOTHING_TO_DO;
  const bool downEnded = down.status != syncProcess::Status::PENDING && down.status != syncProcess::Status::RUNNING;
  return down.status == syncProcess::Status::SKIPPED || (nothingToSync && !downEnded);
}

}  // namespace statsSteps

#endif
