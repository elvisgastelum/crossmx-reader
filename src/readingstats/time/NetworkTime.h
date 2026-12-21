#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// Waits for the next SNTP step, for the paths that need fresh network time: an upload that must date held sessions
// first, and Sync clock now. The wait ends on the step generation that the sntp_sync_time override
// (SntpStep.cpp) bumps from the SNTP task, read through timeSource::snapshot() under the same lock; it
// never polls sntp_get_sync_status(), whose one-shot COMPLETED would be taken from lib/TrustedTime.
//
// Call it from the main task, outside any RenderLock or FrameBufferLoan: it blocks for up to WAIT_MS.
namespace networkTime {

constexpr uint32_t WAIT_MS = 10000;
// The wait asks once more when this much time has passed without a step. lwIP repeats a lost request only
// after 15 s, past the whole wait, and the restart drops the answer to a request the join just sent.
constexpr uint32_t RETRY_MS = 2500;

enum class Wait : uint8_t {
  ARRIVED,    // a step came in during the wait
  TIMED_OUT,  // none came in the time given
  STOPPED,    // the stop function asked to end the wait
};

// Polled before the first wait and then every POLL_MS; returns true to end the wait with STOPPED. A step that
// arrived by then wins over the stop.
using StopFn = bool (*)(void* context);

// True while the system clock is not trusted network time (timeSource::Snapshot::trustedAt): no sync in this
// power-on or, when the clock keeps running in sleep, the last one is clockPolicy::TRUST_S old or more.
bool needed();

// Asks the network for the time now, also when SNTP already runs from an earlier join: it restarts a
// running SNTP and starts one that is off. Does not wait.
void request();

// Always asks the network again. It restarts SNTP (an earlier failed attempt in the same wake slows its retries, and
// trustedtime::startSync() returns early while SNTP is already on), then waits for the generation to change, even
// when this power-on already has a step: the clock drifts across weeks of deep sleep.
Wait waitForNewStep(uint32_t timeoutMs = WAIT_MS, StopFn stop = nullptr, void* stopContext = nullptr);

}  // namespace networkTime

#endif
