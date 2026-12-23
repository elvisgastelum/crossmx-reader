#pragma once

#if CROSSMX_READING_STATS

#include <Arduino.h>
#include <SyncDeadline.h>

#include <algorithm>
#include <cstdint>

#include "SyncProcess.h"

// Applies the limit and the stop of a running step to every request sent while it lives: a stop aborts the request
// under way and no other is sent. Each request also gets at most SyncDeadline::REQUEST_LIMIT_MS. Make it before the
// SyncRequest, which it must outlive. Main task only, one at a time.
class StepLimit {
 public:
  explicit StepLimit(const syncProcess::StepInput& input) : deadline(clock, start(input)) { running.input = &input; }
  ~StepLimit() { running.input = nullptr; }
  StepLimit(const StepLimit&) = delete;
  StepLimit& operator=(const StepLimit&) = delete;

  // True once no further request is sent. Only while a StepLimit lives.
  static bool cut() { return static_cast<uint32_t>(clock()) - running.startedAt >= running.limitMs; }

 private:
  // For a step without a limit. SyncDeadline compares times as signed 32-bit differences.
  static constexpr uint32_t NO_LIMIT_MS = INT32_MAX;

  // The step that runs, for clock(): SyncDeadline takes a clock without a context.
  struct Running {
    const syncProcess::StepInput* input;
    uint32_t startedAt;
    uint32_t limitMs;
  };
  static inline Running running{};

  // millis(), but a stop spends the whole limit at once.
  static unsigned long clock() {
    if (!running.input) return running.startedAt;
    if (running.input->stop(running.input->stopContext)) return running.startedAt + running.limitMs;
    return millis();
  }

  // SyncDeadline reads the clock when it is made. No stop is polled yet, or the start would already be the end.
  static uint32_t start(const syncProcess::StepInput& input) {
    running.input = nullptr;
    running.startedAt = static_cast<uint32_t>(millis());
    running.limitMs = input.limitMs == 0 ? NO_LIMIT_MS : std::min(input.limitMs, NO_LIMIT_MS);
    return running.limitMs;
  }

  SyncDeadline deadline;
};

#endif
