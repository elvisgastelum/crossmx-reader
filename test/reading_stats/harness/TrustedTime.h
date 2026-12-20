// Host stub for reading-stats tests.
#pragma once
#include <cstdint>

namespace fake {
inline int64_t now = 1800000000;      // trustedNow(): 0 means no floor and no network time
inline int64_t rawTime = 1800000000;  // what time() returns to the time-state module
inline bool syncResult = true;        // what syncNow() reports
inline uint32_t lastSyncTimeoutMs = 0;
inline int syncCalls = 0;
inline int noteCalls = 0;
inline int startSyncCalls = 0;
}  // namespace fake
namespace trustedtime {
inline int64_t trustedNow() { return fake::now; }
inline void note() { ++fake::noteCalls; }
inline void startSync() { ++fake::startSyncCalls; }
inline bool syncNow(const uint32_t timeoutMs) {
  ++fake::syncCalls;
  fake::lastSyncTimeoutMs = timeoutMs;
  return fake::syncResult;
}
}  // namespace trustedtime
