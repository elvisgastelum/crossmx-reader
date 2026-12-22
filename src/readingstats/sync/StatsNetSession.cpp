#if CROSSMX_READING_STATS

#include "StatsNetSession.h"

#include "ManualSync.h"
#include "readingstats/held/HeldSessions.h"

namespace {

using syncProcess::Status;
using syncProcess::StepId;

struct Listener {
  dating::NoticeFn notice;
  void* context;
  wifiJoin::StopFn stop;
  void* stopContext;
};

void onStep(void* const context, const StepId step, const syncProcess::Report& report) {
  const auto& listener = *static_cast<const Listener*>(context);
  if (step != StepId::CLOCK || (listener.stop && listener.stop(listener.stopContext))) return;
  switch (report[step].status) {
    case Status::RUNNING:
      return listener.notice(listener.context, dating::Notice::GETTING_TIME);
    case Status::UNFINISHED:
      return listener.notice(listener.context, dating::Notice::TIMED_OUT);
    case Status::DONE:
      return listener.notice(listener.context, dating::Notice::READY);
    case Status::PENDING:
    case Status::SKIPPED:
    case Status::FAILED:
      return;
  }
}

}  // namespace

StatsPull::State StatsNetSession::refresh(GfxRenderer& renderer, const dating::NoticeFn notice,
                                          void* const noticeContext, const wifiJoin::StopFn stop,
                                          void* const stopContext) {
  const StatsPull::State gate = StatsPull::precheck();
  // Held sessions may fill an empty log once they are dated.
  const bool waitsForDating = gate == StatsPull::State::NO_SESSIONS && heldSessions::count() > 0;
  if (gate != StatsPull::State::OK && !waitsForDating) return gate;

  Listener listener{notice, noticeContext, stop, stopContext};
  const manualSync::Result result = manualSync::run({.renderer = renderer,
                                                     .onStep = notice ? onStep : nullptr,
                                                     .context = &listener,
                                                     .stop = stop,
                                                     .stopContext = stopContext});
  if (result.outcome == manualSync::Outcome::CANCELLED) return StatsPull::state();
  if (result.downloaded != StatsPull::State::NEVER_SYNCED) return result.downloaded;
  // The sessions that were held could not be dated.
  const bool stillEmpty = result.report[StepId::STATS_DOWN].skip == syncProcess::Skip::NOTHING_TO_DO;
  return stillEmpty ? StatsPull::State::NO_SESSIONS : StatsPull::State::FAILED;
}

#endif
