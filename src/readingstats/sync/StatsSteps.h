#pragma once

#if CROSSMX_READING_STATS

#include "StatsPull.h"
#include "StatsSyncClient.h"
#include "SyncProcess.h"

class GfxRenderer;

// The two statistics steps of the shared sync process. Up sends the new reading sessions and the changed counter
// snapshots; down fetches the server figures into the StatsPull cache. Neither needs an open book: the server is
// probed with the newest book of the session log.
//
// A server without the statistics (stock KOSync), no account and an empty session log are SKIPPED, never FAILED:
//   NO_ACCOUNT      no sync account is set
//   UNSUPPORTED     a KOSync server, or the server answered 404
//   NOTHING_TO_DO   the session log is empty (StatsPull::State::NO_SESSIONS)
//
// The step's limit and stop end a request under way; each request also gets at most SyncDeadline::REQUEST_LIMIT_MS.
// What the server acknowledged before that stays acknowledged. The rest is sent by the next run.
namespace statsSteps {

// One per run: make a new one each time, and keep it alive until syncProcess::run() returns.
struct Context {
  // The C3 lends its framebuffer to the requests, and it comes back white. Other chips do not use it.
  GfxRenderer* renderer = nullptr;
  StatsSyncClient::Mode mode = StatsSyncClient::Mode::SLEEP;
  // What the probe of the up step answered, so the down step does not send it again.
  StatsPull::State offer = StatsPull::State::NEVER_SYNCED;
};

// Only the user's own sync asks again for an endpoint the server did not have.
constexpr Context contextFor(const syncProcess::Trigger trigger, GfxRenderer* renderer) {
  return {renderer,
          trigger == syncProcess::Trigger::MANUAL ? StatsSyncClient::Mode::REFRESH : StatsSyncClient::Mode::SLEEP};
}

syncProcess::Step up(Context& context);
syncProcess::Step down(Context& context);

// The splash shows one line for both steps. It is hidden when neither had anything to do.
constexpr bool lineHidden(const syncProcess::Report& report) {
  return report[syncProcess::StepId::STATS_UP].status == syncProcess::Status::SKIPPED &&
         report[syncProcess::StepId::STATS_DOWN].status == syncProcess::Status::SKIPPED;
}

}  // namespace statsSteps

#endif
