#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// The one place the fork reads what is known about the time: later stories (session stamps, stats, screens,
// upload, the clock) ask here and never read halClock, trustedtime or time() themselves.
//
//  - Trusted: SNTP has set the clock since power-on, or the clock chip holds a plausible date.
//    A plausible chip date counts even when trustedtime::adopt() vetoed the chip at boot (it read more than a
//    year ahead of the floor): trust here means "a date source exists", not "time() came from the chip".
//  - Estimated: no network time and no chip date yet, but the floor restored at boot gives time() a last-known
//    time plus uptime. Dates from it can be off by the days the device sat powered off or drifted.
//  - Never synced: no floor and no SNTP. time() counts from near 0 and is not a date.
namespace timeState {

enum class State : uint8_t { Trusted, Estimated, NeverSynced };

struct Info {
  State state;
  // Raw time(), not trustedtime::trustedNow(): the floor would hide a step back. 0 while never synced.
  int64_t knownNow;
};

// What the state depends on, so the rules can be tested without a clock.
struct Inputs {
  bool sntpThisPowerOn;  // timeSource::snapshot().trusted
  bool chipPlausible;    // the clock chip holds a date inside the supported window
  bool floorKnown;       // trustedtime::trustedNow() != 0
  int64_t rawNow;        // time()
};

Info classify(const Inputs& in);

// Reads the inputs from the clock, the chip, the floor and the SNTP record, then classifies them.
Info now();

// The clock chip's UTC epoch while it holds a plausible date. False without a chip or with an unset one.
bool chipEpoch(int64_t& out);

// time() as it is, a date or not: the system clock counts from the restored floor, or from 0 when never synced.
int64_t rawTime();

}  // namespace timeState

#endif
