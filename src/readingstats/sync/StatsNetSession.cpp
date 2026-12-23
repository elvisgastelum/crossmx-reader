#if CROSSMX_READING_STATS

#include "StatsNetSession.h"

#include "ManualSync.h"
#include "readingstats/held/HeldSessions.h"

using syncProcess::StepId;

StatsPull::State StatsNetSession::refresh(GfxRenderer& renderer, const wifiJoin::StopFn stop, void* const stopContext) {
  const StatsPull::State gate = StatsPull::precheck();
  // Held sessions may fill an empty log once they are dated.
  const bool waitsForDating = gate == StatsPull::State::NO_SESSIONS && heldSessions::count() > 0;
  if (gate != StatsPull::State::OK && !waitsForDating) return gate;

  const manualSync::Result result = manualSync::run({.renderer = renderer, .stop = stop, .stopContext = stopContext});
  if (result.outcome == manualSync::Outcome::CANCELLED) return StatsPull::state();
  if (result.downloaded != StatsPull::State::NEVER_SYNCED) return result.downloaded;
  // The sessions that were held could not be dated.
  const bool stillEmpty = result.report[StepId::STATS_DOWN].skip == syncProcess::Skip::NOTHING_TO_DO;
  return stillEmpty ? StatsPull::State::NO_SESSIONS : StatsPull::State::FAILED;
}

#endif
