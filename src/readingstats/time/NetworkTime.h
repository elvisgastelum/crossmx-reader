#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// Waits for the first SNTP step of this power-on, for the upload paths that must date held sessions
// before they upload. The wait ends on the step generation that the sntp_sync_time override
// (SntpStep.cpp) bumps from the SNTP task, read through timeSource::snapshot() under the same lock; it
// never polls sntp_get_sync_status(), whose one-shot COMPLETED would be taken from lib/TrustedTime.
//
// Call it from the main task, outside any RenderLock or FrameBufferLoan: it blocks for up to WAIT_MS.
namespace networkTime {

constexpr uint32_t WAIT_MS = 10000;
// Both waits ask once more when this much time has passed without a step. lwIP repeats a lost request only
// after 15 s, past the whole wait, and the restart drops the answer to a request the join just sent.
constexpr uint32_t RETRY_MS = 2500;

enum class Wait : uint8_t {
  TRUSTED,    // this power-on already has a step: no wait, SNTP untouched
  ARRIVED,    // a step came in during the wait
  TIMED_OUT,  // none came in WAIT_MS
};

// True while this power-on has no step, so waitForStep() would wait.
bool needed();

// Asks the network for the time now, also when SNTP already runs from an earlier join: it restarts a
// running SNTP and starts one that is off. Does not wait.
void request();

// Returns at once when a step was seen this power-on. Otherwise it first restarts SNTP from here (an
// earlier failed attempt in the same wake slows its retries, and trustedtime::startSync() returns early
// while SNTP is already on), then waits for the generation to change.
Wait waitForStep(uint32_t timeoutMs = WAIT_MS);

// Sync clock now on a board without a chip: always asks the network again. It restarts SNTP the same way and
// waits for the next step even when this power-on already has one, since the clock drifts across weeks of
// deep sleep. Returns ARRIVED or TIMED_OUT, never TRUSTED.
Wait waitForNewStep(uint32_t timeoutMs = WAIT_MS);

}  // namespace networkTime

#endif
