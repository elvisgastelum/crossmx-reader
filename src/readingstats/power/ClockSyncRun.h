#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "network/WifiJoin.h"
#include "readingstats/time/NetworkTime.h"

// One clock correction over a saved Wi-Fi network: no screen, book, session, dating, upload or plugin event. The
// caller needs the SD card mounted. A silent wake and the "Syncing device" page of a normal wake use it.
namespace clockSyncRun {

enum class Result : uint8_t {
  SYNCED,       // a new SNTP step came in
  NO_NETWORK,   // nothing saved, or none of the saved networks in range
  JOIN_FAILED,  // every network tried timed out
  NO_TIME,      // joined, but no step came in networkTime::WAIT_MS
  STOPPED,      // options.stop asked to end the run
  TIME_LIMIT,   // options.limitMs ran out
};

struct Options {
  const char* logTag;
  uint32_t limitMs;                            // for the whole run without the radio stop; 0 = none
  uint32_t timeWaitMs = networkTime::WAIT_MS;  // for the network time after the join
  wifiJoin::StopFn stop = nullptr;
  void* stopContext = nullptr;
};

// Joins with a scan, waits for a new step, then always stops the radio and only after that moves the correction the
// step queued to the SD card (stepLog::save()). Held sessions stay held. Blocks: main task only.
Result run(const Options& options);

}  // namespace clockSyncRun

#endif
