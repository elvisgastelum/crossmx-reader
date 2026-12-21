#pragma once

#include <Logging.h>
#include <SecureHttpClient.h>

#include <algorithm>
#include <cstdint>
#include <functional>

// One time limit for all requests of one sync. Create it on the stack of the task that runs the
// sync; it must outlive any SyncRequest used under it, because that request's HTTP client keeps
// the shorter timeout. Without one, requests keep the client's default timeout.
// Not thread-safe: all syncs run on the loop task.
class SyncDeadline {
 public:
  using Clock = unsigned long (*)();  // millis(), or a fake clock in host tests
  static constexpr uint32_t REQUEST_LIMIT_MS = 5000;

  SyncDeadline(Clock clock, uint32_t totalMs, uint32_t requestMs = REQUEST_LIMIT_MS)
      : readClock(clock),
        start(static_cast<uint32_t>(clock())),
        total(totalMs),
        perRequest(requestMs),
        previous(active) {
    active = this;
  }
  ~SyncDeadline() { active = previous; }
  SyncDeadline(const SyncDeadline&) = delete;
  SyncDeadline& operator=(const SyncDeadline&) = delete;

  // Sends like http.sendRequest(), but each request gets at most REQUEST_LIMIT_MS or the time left,
  // and nothing is sent once the total is spent (-1, as for a lost connection).
  // A DNS lookup, TCP connect or blocked upload cannot be interrupted, so a request may end later.
  static int send(freeink::SecureHttpClient& http, const char* method, const uint8_t* payload, size_t length,
                  const std::function<bool(const uint8_t*, size_t)>& onData) {
    const SyncDeadline* deadline = active;
    if (!deadline) return http.sendRequest(method, payload, length, onData);
    const Clock clock = deadline->readClock;
    const uint32_t now = static_cast<uint32_t>(clock());
    const uint32_t elapsed = now - deadline->start;  // wrap-safe
    if (elapsed >= deadline->total) {
      LOG_ERR("SYNC", "Sync time limit reached; request not sent");
      return -1;
    }
    const uint32_t limit = std::min(deadline->perRequest, deadline->total - elapsed);
    http.setTimeout(limit);
    // Captures two words so the std::function does not allocate. The client keeps a copy, so
    // nothing here may refer to this stack frame.
    const uint32_t end = now + limit;
    return http.sendRequest(method, payload, length, onData,
                            [clock, end]() { return static_cast<int32_t>(static_cast<uint32_t>(clock()) - end) >= 0; });
  }

 private:
  Clock readClock;
  uint32_t start;
  uint32_t total;
  uint32_t perRequest;
  const SyncDeadline* previous;
  inline static const SyncDeadline* active = nullptr;
};
