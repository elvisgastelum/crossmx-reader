#pragma once

#if CROSSMX_READING_STATS

#include "SyncProcess.h"

// The clock step of the shared sync process: it only waits for new network time. The join, the radio and the dating of
// held sessions belong to syncProcess::run().
//
// A board without a clock chip asks in every run. A board with one asks only while its time is not set, and the
// answer then sets the chip: once that worked, the step is skipped (Skip::TIME_SET) and causes no join.
//
//   DONE        new network time came in
//   UNFINISHED  none in networkTime::WAIT_MS, or the limit or a stop cut the wait
// Without a network the process itself reports FAILED.
//
// Main task only, with the settings loaded and the SD card mounted.
namespace clockStep {

// Call it just before syncProcess::run(). Fills context.clockChip and context.timeSet. The step is empty
// (Skip::NO_STEP) when automaticSync::allowsWifi() says no. That covers this step only: the caller asks for the run.
syncProcess::Step make(syncProcess::Context& context);

// Whether the clock chip holds the time. False without a chip, for a chip that lost its power, and for one that a
// manual setting marks as wrong.
bool chipTimeSet();

}  // namespace clockStep

#endif
