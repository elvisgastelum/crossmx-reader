#pragma once

#include <cstdint>

// Joins a saved Wi-Fi network without a screen of its own: for the sleep path and the shared sync process.
// The caller checks for an existing connection first; join() does not.
//
// join() blocks for up to 10 s per network and a scan, so call it from the main task only. It needs no
// activity. The caller owns the radio afterwards: on every result except JOINED the helper leaves it as
// it is (station mode, maybe still trying), so the caller turns it off.
namespace wifiJoin {

// Which saved networks join() tries, in order, at most two.
enum class Pick : uint8_t {
  LAST_THEN_OTHER,  // no scan: the last network used, then the first other saved one
  SCAN_IF_SEVERAL,  // one saved network is tried directly; with several, a scan finds those in range
  SCAN_ALWAYS,      // always scan and try only saved networks the scan found
};

enum class Result : uint8_t {
  JOINED,
  NO_NETWORK,  // nothing saved, or none of the saved networks in range
  FAILED,      // every network tried timed out
  STOPPED,     // options.stop asked to end the call
  TIME_LIMIT,  // options.limitMs ran out
};

// Polled before every wait; returns true to end the call with STOPPED.
using StopFn = bool (*)(void* context);

struct Options {
  Pick pick;
  const char* logTag;
  uint32_t limitMs = 0;  // for the whole call, counted from its start; 0 = none
  StopFn stop = nullptr;
  void* stopContext = nullptr;
};

constexpr uint32_t NETWORK_TIMEOUT_MS = 10000;  // for each network
constexpr uint32_t POLL_MS = 100;               // between checks of stop and limit; a radio start or stop can add to it
constexpr uint16_t SLEEP_MIN_BATTERY = 20;      // percent

// On JOINED it also asks the network for the time (see requestNetworkTime()).
Result join(const Options& options);

// Asks for network time now, also when SNTP already runs from an earlier join. Every station join is a
// chance to snap the clock floor, so each join path calls it once the network is up.
void requestNetworkTime();

// A battery that could not be read does not stop the sleep join; a known level below SLEEP_MIN_BATTERY does.
bool sleepBatteryAllows(bool known, uint16_t percent);

}  // namespace wifiJoin
