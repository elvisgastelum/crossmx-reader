#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "TimeSource.h"

// The corrections of past syncs, kept in one small file until the held sessions they cover are dated. Used only
// when the clock keeps running in sleep (clockPolicy::keepsClock()): then a power-on sees many syncs, and a session
// belongs to the one that came after it, not to the first. With the policy off no call reads or writes the file.
//
// The SNTP task queues each correction in RTC memory (timeSource); save() moves the queue to the file from the main
// task. load() returns the file and the queue together, so a reader never depends on when the last save ran.
//
// File, little-endian: u8 version, u8 count, 2 zero bytes, `count` records of 32 bytes (u32 span, u32 generation,
// i64 previousSync, i64 before, i64 after), u32 CRC-32 of everything before it. A file with another version or a
// wrong size or CRC reads as empty, and the next save replaces it.
namespace stepLog {

constexpr char PATH[] = "/.crosspoint/reading_steps.bin";
constexpr char TEMP_PATH[] = "/.crosspoint/reading_steps.tmp";
constexpr char BACKUP_PATH[] = "/.crosspoint/reading_steps.bin.bak";
constexpr uint8_t VERSION = 1;
constexpr size_t HEADER_SIZE = 4;
constexpr size_t RECORD_SIZE = 32;
constexpr size_t MAX_CORRECTIONS = 32;
constexpr size_t MAX_FILE_SIZE = HEADER_SIZE + MAX_CORRECTIONS * RECORD_SIZE + 4;

// About 1 KB: keep it on the heap.
struct Corrections {
  timeSource::Correction items[MAX_CORRECTIONS + timeSource::MAX_PENDING];
  size_t count;

  // The step that ended step generation `generation` of `span`. Null when none is known.
  const timeSource::Correction* find(uint32_t span, uint32_t generation) const;
};

// Fills `out` with the file and the queue. False when the file is there but could not be read: the caller must not
// take a missing correction for a lost one. Any task; it never writes. Heap: one file buffer, freed on return.
bool load(Corrections& out);

// Main task. Moves the queue to the file with one replace; nothing to do when the queue is empty. Corrections of
// earlier spans that no undated held session needs are dropped. Those of this power-on stay, because a session still
// open in the reader may need one. Over MAX_CORRECTIONS the oldest that no held session needs goes first. False when
// it could not: the queue is kept for the next call.
bool save();

// The network-time start of a session stamped at `raw` before the correction `step`. The first step of a power-on
// counts whole: the clock was wrong from the start. A later one was built up since the sync before it, so the session
// gets the part for the time that had passed.
int64_t correctedStart(const timeSource::Correction& step, int64_t raw);

}  // namespace stepLog

#endif
