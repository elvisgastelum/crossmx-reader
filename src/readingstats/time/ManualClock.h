#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// A manual clock setting: an offset over raw time(), for a board that has no network time. time() never moves and
// the trustedtime floor is never touched, so a manual set raises or lowers neither. The offset is kept in RTC memory
// (timeSource::ManualRecord) on the X4 and on a chip board whose chip has no reading, and in NVS against the chip
// reading on a chip board whose chip has one. Either way an SNTP step voids it: it is tied to the step generation.
// A power loss voids the RTC copy; the NVS copy also dies when the chip reads earlier than it did at the set.
// Reads (now, rawOffset) may run on any task and never write NVS. A void NVS record is removed by poll(), on the
// main task; a power cut before that poll can keep it (a step since the set, then a power loss).
namespace manualClock {

enum class Set : uint8_t { SET, REJECTED, FAILED, HELD_FAILED };

// SET: stored, held records got their manual starts. REJECTED: utc outside 2025-01-01..2100-01-01 (the timeState
// plausible window), SNTP has set the clock this power-on, or a step is under way; nothing stored. The offset could
// not be read back after the store also reads REJECTED. FAILED: storage failed; nothing stored. HELD_FAILED: stored
// and in effect, but the held rewrite failed.
Set set(int64_t utc);

// The storage half of set(): validates and stores the offset, and returns its generation. Writes no held records.
// Main task only.
Set store(int64_t utc, uint32_t& offsetGeneration);

// Main loop, main task. Removes a void NVS record, so a power cut cannot revive it. It looks on its first call and
// when the step generation changed or a read found the record void; never mid-step.
void poll();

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
