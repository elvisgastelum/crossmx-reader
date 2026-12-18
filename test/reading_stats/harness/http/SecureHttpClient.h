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
};
struct Response {
  int status = 200;  // < 0 is a transport failure, as the real client reports it
  std::string body;
  bool complete = true;  // false: the connection dropped before the body ended
  size_t chunk = 0;      // delivery chunk size; 0 sends the body in one chunk
};
inline std::vector<Request> requests;
// One entry per request, in order. With none left the request fails with -1 (no connection).
inline std::deque<Response> responses;
inline std::string invalidUrl;  // begin() fails for this URL
inline size_t chunksDelivered = 0;

inline void reset() {
  requests.clear();
  responses.clear();
  invalidUrl.clear();
  chunksDelivered = 0;
}
inline void reply(const int status, std::string body = "", const bool complete = true, const size_t chunk = 0) {
  responses.push_back({status, std::move(body), complete, chunk});
}
}  // namespace fakehttp

namespace freeink {
class SecureHttpClient {
 public:
  using DataCallback = std::function<bool(const uint8_t* data, size_t len)>;

  void setInsecure() {}
  bool begin(const std::string& url) {
    headers_.clear();
    complete_ = false;
    url_ = url;
    return url != fakehttp::invalidUrl;
  }
  void addHeader(const std::string& name, const std::string& value) { headers_.emplace_back(name, value); }
  int sendRequest(const char* method, const uint8_t* payload, const size_t length, const DataCallback& onData) {
    fakehttp::requests.push_back(
        {method, url_, std::string(reinterpret_cast<const char*>(payload), payload ? length : 0), headers_});
    complete_ = false;
    status_ = 0;
    if (fakehttp::responses.empty()) return -1;
    const fakehttp::Response response = fakehttp::responses.front();
    fakehttp::responses.pop_front();
    if (response.status < 0) return response.status;
    status_ = response.status;
    const size_t step = response.chunk ? response.chunk : (response.body.empty() ? 1 : response.body.size());
    for (size_t at = 0; at < response.body.size(); at += step) {
      const size_t size = std::min(step, response.body.size() - at);
      ++fakehttp::chunksDelivered;
      if (!onData(reinterpret_cast<const uint8_t*>(response.body.data() + at), size)) return response.status;
    }
    complete_ = response.complete;
    return response.status;
  }
  bool responseComplete() const { return complete_; }
  int getStatus() const { return status_; }

 private:
  std::string url_;
  std::vector<std::pair<std::string, std::string>> headers_;
  bool complete_ = false;
  int status_ = 0;
};
}  // namespace freeink
