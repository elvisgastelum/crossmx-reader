#pragma once

#if CROSSMX_READING_STATS

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>
#include <string>

class SyncRequest;

// Stats requests to the CrossPoint Sync server. Every request goes through SyncRequest::exchange,
// so stats reuse the upstream transport, buffer and auth headers.
//
// Status mapping:
//   200 (and, for a PUT, "counter_ids": 1)   OK; clears an unsupported mark
//   401                                      SIGN_IN_FAILED; nothing is stored
//   404                                      UNSUPPORTED; the endpoint is marked for this account
//   404 from BOOK_ACTIVITY                   NOT_FOUND; the server does not know that book
//                                            (docs/API.md), so nothing is marked
//   anything else (0, 5xx, 200 without ack)  TRANSIENT; the caller keeps its data and retries
//                                            on the next sync
class StatsSyncClient {
 public:
  // One bit each in the mark file: append only, never reorder.
  enum class Endpoint : uint8_t { COUNTERS_GLOBAL, COUNTERS_BOOKS, SUMMARY, OVERVIEW, ACTIVITY, BOOK_ACTIVITY };
  enum class Outcome : uint8_t { OK, NOT_OFFERED, SIGN_IN_FAILED, UNSUPPORTED, NOT_FOUND, TRANSIENT };
  // SLEEP skips marked endpoints without a request. REFRESH (the manual Refresh) is the retry
  // path: it sends to marked endpoints too, and a success clears the mark.
  enum class Mode : uint8_t { SLEEP, REFRESH };

  // Endpoints answered 404, per account. File layout: u8 VERSION, u8 mask (bit = Endpoint),
  // u16 account length (little-endian), account bytes. A file with another version or
  // account reads as no marks.
  struct Unsupported {
    static constexpr char PATH[] = "/.crosspoint/reading_stats_sync.bin";
    static constexpr uint8_t VERSION = 1;
    static uint8_t load();
    static bool save(uint8_t mask);
  };

  // The upstream gate for sync extensions (src/sync/SyncEngine.cpp:24-37): not a KOSync server,
  // credentials set, and the bookmarks probe answers sync_version 2. Sends one request.
  // A copy, because syncExtensions keeps its gate local; keep both in step. The sleep sync passes
  // syncExtensions' own result to the constructor instead. documentHash is any known book's hash,
  // such as the newest session-log line's; with none, the gate is closed.
  static bool offered(SyncRequest& sync, const std::string& documentHash);

  // offered: the gate result. When false every call returns NOT_OFFERED and sends nothing.
  StatsSyncClient(SyncRequest& sync, bool offered, Mode mode);

  // GET baseUrl + path. On OK doc holds the body read through filter (see SyncRequest::exchange).
  Outcome get(Endpoint endpoint, const std::string& path, JsonDocument& doc, const JsonDocument& filter,
              uint8_t nestingLimit, size_t maxBody);
  // The whole JSON text of the last get() that returned OK, until the next request. It has no terminator:
  // stop at the end of the root object, below SyncRequest::BUFFER_SIZE.
  const char* body() const;
  // PUT of the first length bytes at sync.body() to baseUrl + path. OK only when the answer
  // acknowledges counter ids, as docs/API.md requires; response then holds "until".
  Outcome put(Endpoint endpoint, const std::string& path, size_t length, JsonDocument& response);

  // The Unsupported bits of the endpoints this client answers without a request.
  uint8_t skipped() const { return mode == Mode::SLEEP ? marks : 0; }

 private:
  bool skip(Endpoint endpoint, Outcome& outcome) const;
  Outcome finish(Endpoint endpoint, int status, bool acknowledged);

  SyncRequest& sync;
  const bool isOffered;
  const Mode mode;
  uint8_t marks;
};

#endif
