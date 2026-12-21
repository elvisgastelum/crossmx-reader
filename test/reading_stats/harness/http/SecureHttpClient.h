// Host stub for reading-stats transport tests. Records every request and answers from a script;
// never touches the network. Same calls as freeink::SecureHttpClient that SyncRequest uses.
#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace fakehttp {
struct Request {
  std::string method, url, body;
  std::vector<std::pair<std::string, std::string>> headers;
  uint32_t timeoutMs = 0;  // 0: setTimeout() was never called on the client
  bool abortable = false;  // an abort callback was given
};
struct Response {
  int status = 200;  // < 0 is a transport failure, as the real client reports it
  std::string body;
  bool complete = true;        // false: the connection dropped before the body ended
  size_t chunk = 0;            // delivery chunk size; 0 sends the body in one chunk
  uint32_t headerDelayMs = 0;  // wait before the status
  uint32_t chunkDelayMs = 0;   // wait before every body chunk
};
inline std::vector<Request> requests;
// One entry per request, in order. With none left the request fails with -1 (no connection).
inline std::deque<Response> responses;
inline std::string invalidUrl;  // begin() fails for this URL
inline size_t chunksDelivered = 0;
// Fake clock: only a wait inside a request advances it. Tests set it to start near a wrap.
inline uint32_t nowMs = 0;
inline unsigned long clock() { return nowMs; }
// Both are off by default. onRequest runs when a request is recorded, before its response is chosen: it may queue
// one. onTick runs once per millisecond a request waits, so a test can move its own clock along with nowMs.
inline std::function<void(const Request&)> onRequest;
inline void (*onTick)() = nullptr;

inline void reset() {
  nowMs = 0;
  requests.clear();
  responses.clear();
  invalidUrl.clear();
  chunksDelivered = 0;
  onRequest = nullptr;
  onTick = nullptr;
}
inline void reply(const int status, std::string body = "", const bool complete = true, const size_t chunk = 0) {
  responses.push_back({status, std::move(body), complete, chunk});
}
}  // namespace fakehttp

namespace freeink {
class SecureHttpClient {
 public:
  using DataCallback = std::function<bool(const uint8_t* data, size_t len)>;

  using AbortCallback = std::function<bool()>;

  void setInsecure() {}
  void setTimeout(const uint32_t ms) {
    timeoutMs_ = ms;
    timeoutSet_ = true;
  }
  bool begin(const std::string& url) {
    headers_.clear();
    complete_ = false;
    url_ = url;
    return url != fakehttp::invalidUrl;
  }
  void addHeader(const std::string& name, const std::string& value) { headers_.emplace_back(name, value); }
  int GET() {
    return sendRequest("GET", nullptr, 0, [](const uint8_t*, size_t) { return true; });
  }
  int sendRequest(const char* method, const std::string& payload) {
    return sendRequest(method, reinterpret_cast<const uint8_t*>(payload.data()), payload.size(),
                       [](const uint8_t*, size_t) { return true; });
  }
  int sendRequest(const char* method, const uint8_t* payload, const size_t length, const DataCallback& onData,
                  const AbortCallback& shouldAbort = nullptr) {
    fakehttp::requests.push_back({method, url_,
                                  std::string(reinterpret_cast<const char*>(payload), payload ? length : 0), headers_,
                                  timeoutSet_ ? timeoutMs_ : 0, static_cast<bool>(shouldAbort)});
    if (fakehttp::onRequest) fakehttp::onRequest(fakehttp::requests.back());
    complete_ = false;
    aborted_ = false;
    status_ = 0;
    if (fakehttp::responses.empty()) return -1;
    const fakehttp::Response response = fakehttp::responses.front();
    fakehttp::responses.pop_front();
    if (!wait(response.headerDelayMs, shouldAbort)) return -1;
    if (response.status < 0) return response.status;
    status_ = response.status;
    const size_t step = response.chunk ? response.chunk : (response.body.empty() ? 1 : response.body.size());
    for (size_t at = 0; at < response.body.size(); at += step) {
      if (!wait(response.chunkDelayMs, shouldAbort)) return response.status;
      const size_t size = std::min(step, response.body.size() - at);
      ++fakehttp::chunksDelivered;
      if (!onData(reinterpret_cast<const uint8_t*>(response.body.data() + at), size)) return response.status;
    }
    complete_ = response.complete;
    return response.status;
  }
  void end() {}
  bool aborted() const { return aborted_; }
  bool responseComplete() const { return complete_; }
  int getStatus() const { return status_; }

 private:
  // Advances the fake clock 1 ms at a time. False when the abort callback fires or the client's
  // timeout is reached first; only the abort sets aborted().
  bool wait(const uint32_t ms, const AbortCallback& shouldAbort) {
    for (uint32_t waited = 0; waited < ms; ++waited) {
      if (waited >= timeoutMs_) return false;
      ++fakehttp::nowMs;
      if (fakehttp::onTick) fakehttp::onTick();
      if (shouldAbort && shouldAbort()) {
        aborted_ = true;
        return false;
      }
    }
    return true;
  }

  std::string url_;
  std::vector<std::pair<std::string, std::string>> headers_;
  bool complete_ = false;
  bool aborted_ = false;
  bool timeoutSet_ = false;
  uint32_t timeoutMs_ = 15000;
  int status_ = 0;
};
}  // namespace freeink
