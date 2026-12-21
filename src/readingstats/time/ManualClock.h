#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// A manual clock setting: an offset over raw time(), for a board that has no network time. time() never moves and
// the trustedtime floor is never touched, so a manual set raises or lowers neither. The offset is kept in RTC memory
// (timeSource::ManualRecord) on the X4 and on a chip board whose chip has no reading, and in NVS against the chip
// reading on a chip board whose chip has one. The first network time after a set checks it (checkDue, finishCheck):
// within CHECK_TOLERANCE_S the dates stay, over it the clock is corrected. Until then the record waits, even after
// an SNTP step or a power loss; a reader (now, rawOffset) applies the offset only while it holds and never writes.
namespace manualClock {

enum class Outcome : uint8_t { PENDING, ACCEPTED, CORRECTED, UNCHECKED };

// ACCEPTED when |diff| <= this many seconds, CORRECTED when over it.
constexpr int64_t CHECK_TOLERANCE_S = 600;

enum class Set : uint8_t { SET, REJECTED, FAILED, HELD_FAILED };

// SET: stored, held records got their manual starts. REJECTED: utc outside 2025-01-01..2100-01-01 (the timeState
// plausible window), the raw clock is trusted network time (timeSource::Snapshot::trustedAt), or a step is under
// way; nothing stored. The offset could not be read back after the store also reads REJECTED. FAILED: storage
// failed; nothing stored. HELD_FAILED: stored and in effect, but the held rewrite failed.
Set set(int64_t utc);

// The storage half of set(): validates and stores the offset, and returns its generation. Writes no held records.
// Main task only.
Set store(int64_t utc, uint32_t& offsetGeneration);

// Main loop, main task. Once per step generation after network time: when no check is pending and the last stored
// result still says PENDING, the setting was lost to a power loss; stores UNCHECKED. Never mid-step.
void poll();

// Boot, main task, after timeSource::begin(): loads the NVS record into RAM so the render task never opens NVS on
// its first read.
void begin();

// A manual setting waits for its check: the RTC record of this span, or the NVS record in phase ACTIVE. Any task.
bool checkPending();

// What the check found. diff = network time minus manual-based time, in seconds.
struct Due {
  uint32_t offsetGeneration;
  Outcome outcome;
  int64_t diff;
  int64_t networkNow;
};

// Main task. True with the result when network time has arrived and a check is pending; false while a step is under
// way or the clock changed under the read (retry later). A setting is checked only against a step that came after
// it: false while no step has landed since the set. A setting made after an earlier sync (policy on) has no
// recorded step to compare with, so its check ends UNCHECKED with diff 0.
bool checkDue(Due& out);

// Main task. Stores the result, then ends the check: the offset is never applied after this returns. On a chip board
// the chip write stays due (chipWriteDue).
void finishCheck(const Due& due);

// A chip-board NVS record exists, in any phase (ACTIVE or CHECKED). The chip reading is not a date while one exists.
// Any task; never writes.
bool chipOverridden();

// True unless a chip-board NVS record exists. While one does, only chipRepair writes the chip: the check needs the
// chip reading from the set, and CHECKED waits for chipRepair. The same as !chipOverridden(). Any task; never writes.
bool chipSyncAllowed();

// The chip must get network time: the check is done and the NVS record waits for the chip write. Any task.
bool chipWriteDue();

// Main task. The chip was written: drops the NVS record.
void chipWritten();

struct CheckResult {
  Outcome outcome;
  uint32_t offsetGeneration;
  int64_t diff;
  int64_t at;  // network time of the check; 0 while PENDING
};

// The stored result of the last manual setting. False when none was stored.
bool lastCheck(CheckResult& out);

// The manual UTC now, while an offset is in effect. Any task.
bool now(int64_t& out);

// The manual time now minus timeState::rawTime(), and the generation of that setting, for stamping held records.
// Any task.
bool rawOffset(int64_t& offset, uint32_t& offsetGeneration);

namespace detail {
// Forgets the RAM copy of the NVS record, like a reboot (host tests).
void reset();
}  // namespace detail

}  // namespace manualClock

#endif
