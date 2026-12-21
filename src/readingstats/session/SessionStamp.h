#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>
#include <string>

// How a reader session is stamped when it starts and where it goes when it ends.
//
// Every page render takes a stamp: the clock chip's date while the chip holds a plausible one (clk=1
// in the session log) and no chip-board manual setting exists, otherwise the raw system clock. Either
// way the stamp carries the power-on span and the SNTP step generation of that moment (timeSource), and whether the raw
// clock was trusted network time at that moment (`trusted`; a start 6 hours or more after the last sync is held
// when the clock keeps running in sleep). A stamp is never 0 for lack of a date: the raw clock is the answer when
// nothing better exists, and dating (dating::dateAndPublish) turns it into a date later.
//
// At the flush a session goes straight to the sidecar and the session log only when its start was a
// date: from the chip, or from a trusted span that has not seen another step since the start. Any other
// session is held (heldSessions) with its start span and generation, and dating shifts it by the
// step of that span (by the next step, when the clock keeps running in sleep). While a manual time check is pending
// (manualClock::checkPending) every session is held, whatever its start: it is appended only after the check. Sessions
// under 10 s are dropped before this, as always.
namespace sessionStamp {

// What the session start must remember besides its time: the span and step generation it was read in.
struct Tag {
  uint32_t span = 0;
  uint32_t generation = 0;
  bool trusted = false;  // the raw clock was trusted network time at that moment (timeSource::Snapshot::trustedAt)
};

struct Stamp {
  int64_t epoch = 0;  // > 0 always
  bool fromChip = false;
  Tag tag;
};

// What a stamp reads, so the rules can be tested without a clock.
struct Inputs {
  bool chipPlausible = false;
  int64_t chipEpoch = 0;
  int64_t rawNow = 0;        // time()
  bool syncTrusted = false;  // timeSource::Snapshot::trustedAt(rawNow)
  uint32_t span = 0;
  uint32_t generation = 0;
};

Stamp stampFrom(const Inputs& in);

// Reads the chip, time() and timeSource, then stamps.
Stamp take();

enum class Route : uint8_t {
  DIRECT,  // append to the sidecar and the session log now
  HOLD,    // keep it with its tags until dating
};

// Where a session whose start was `fromChip`/`start` goes, given the span and generation now. HOLD whenever
// a manual time check is pending.
Route routeFor(bool fromChip, const Tag& start, uint32_t spanNow, uint32_t generationNow, bool checkPending = false);

// The session's facts at the flush.
struct Facts {
  int64_t start = 0;
  bool fromChip = false;
  Tag tag;
  uint32_t seconds = 0;
  uint16_t pages = 0;
  uint16_t startBp = 0;
  uint16_t endBp = 0;
  const std::string* logDocument = nullptr;     // the id the session log files it under
  const std::string* pluginDocument = nullptr;  // the binary content hash, or null/empty when not computed
  const std::string* title = nullptr;
  const std::string* path = nullptr;
};

enum class Disposition : uint8_t {
  APPEND,   // the caller appends to the sidecar and the log
  HELD,     // stored in the held store; the caller writes nothing more
  DROPPED,  // not stored: an id the log would refuse, or the held store failed
};

// Decides the route for the session at the flush (reading the span and generation now). A held session
// also asks the main loop to date it, which happens at once when this power-on already has a step.
Disposition flushSession(const Facts& facts);

}  // namespace sessionStamp

#endif
