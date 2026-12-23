#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "StatsCache.h"
#include "held/HeldSessions.h"
#include "time/StepLog.h"
#include "time/TimeState.h"

// This device's stats as the screens show them: the cache (the session log) plus the held sessions,
// overlaid at read time at their estimated dates. The overlay is never written into StatsCache and
// never uploaded: uploads read StatsCache::load, which holds only what the log holds.
namespace localStats {

// What the clock says now, as the estimate needs it.
struct Clock {
  uint32_t span = 0;  // timeSource::snapshot().span
  bool hasStep = false;
  int64_t stepBefore = 0;
  int64_t stepAfter = 0;
};

Clock clockNow();

// The start a held session shows at until it is dated, or 0 when none can be estimated (it then
// counts in the totals as undated):
//  - followed by a step in `corrections` (clock policy on): corrected by it, as dating will give it;
//  - stamped after a step (generation above 0): its raw start, already network time;
//  - stamped before the first step of this power-on, which has one: raw + (after - before), as
//    dating will give it;
//  - otherwise its raw start when that reads a date: the clock counted from the floor restored at
//    boot, so it can be off by the days the device sat powered off. A raw start before 2000 (never
//    synced) is no date.
// A record that already has its dated start gives that start; one with a manual start (a manual clock setting)
// gives that, ahead of the rules above.
int64_t estimatedStart(const heldSessions::Held& held, const Clock& clock,
                       const stepLog::Corrections* corrections = nullptr);

// Adds the held sessions to a loaded Summary in RAM, with their pages. Skips records that already have
// their dated start: heldSessions::commit stores it before it writes the log line, so after a cut such
// a record may or may not be in the log. It is left out until the next dating run publishes or clears
// it, rather than counted twice. False when the held file could not be read; summary then holds the
// records read before the failure. Heap: heldSessions::forEach's walk buffer, about 2 KB, and with
// the clock policy on the corrections, about 2 KB more, freed on return. With the policy off, nothing when there is no
// held file.
bool addHeld(StatsCache::Summary& summary, const Clock& clock);

// The oldest estimated day of the held sessions addHeld adds, for a screen that leaves them out: a day from it on may
// miss reading. 0 when one has no estimate, NO_DAY when nothing is held. Heap as for addHeld.
int32_t oldestUndatedDay(const Clock& clock);

// StatsCache::load, then addHeld. False when the cache could not be loaded; a held file that cannot
// be read adds only the records read before the failure.
bool load(StatsCache::Summary& out);

struct Today {
  int32_t day = StatsMath::NO_DAY;  // NO_DAY while never synced
  timeState::State state = timeState::State::NeverSynced;
};

// Today from the time state, on any board: trusted, or estimated from the restored last-known time
// plus uptime. A chip with a date gives the chip's day. Never synced: no day, so no day figures;
// totals still count every session.
Today today();

}  // namespace localStats

#endif
