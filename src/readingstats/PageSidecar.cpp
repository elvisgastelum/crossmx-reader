#if CROSSMX_READING_STATS

#include "PageSidecar.h"

#include <HalStorage.h>
#include <Logging.h>

namespace PageSidecar {
namespace {

bool validStart(const int64_t sessionStart) { return sessionStart > 0 && sessionStart <= int64_t{UINT32_MAX}; }

uint32_t readU32(const uint8_t* in) {
  return uint32_t{in[0]} | uint32_t{in[1]} << 8 | uint32_t{in[2]} << 16 | uint32_t{in[3]} << 24;
}

}  // namespace

bool append(const int64_t sessionStart, const uint16_t forwardPages) {
  if (!validStart(sessionStart)) return false;
  const auto start = static_cast<uint32_t>(sessionStart);
  const uint8_t record[RECORD_SIZE] = {
      static_cast<uint8_t>(start),       static_cast<uint8_t>(start >> 8),   static_cast<uint8_t>(start >> 16),
      static_cast<uint8_t>(start >> 24), static_cast<uint8_t>(forwardPages), static_cast<uint8_t>(forwardPages >> 8),
  };

  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_RDWR | O_CREAT);
  if (!file) {
    LOG_ERR("RSP", "Failed to open the page sidecar");
    return false;
  }
  size_t size = file.size();
  uint8_t version = 0;
  if (size > 0 && (!file.seek(0) || file.read(&version, 1) != 1)) {
    // A read error is not an unknown version: keep the saved records.
    file.close();
    LOG_ERR("RSP", "Failed to read the page sidecar version");
    return false;
  }
  bool ok = true;
  if (version != VERSION) {
    // Empty, or a layout this build cannot read: start the file over.
    const uint8_t header = VERSION;
    ok = file.truncate(0) && file.seek(0) && file.write(&header, 1) == 1;
    size = 1;
  } else {
    // A power cut can leave a partial record, which would shift every later one.
    const size_t whole = 1 + (size - 1) / RECORD_SIZE * RECORD_SIZE;
    if (whole != size) ok = file.truncate(whole);
    size = whole;
  }
  ok = ok && file.seek(size) && file.write(record, RECORD_SIZE) == RECORD_SIZE;
  ok = file.close() && ok;
  if (!ok) LOG_ERR("RSP", "Failed to write the page sidecar");
  return ok;
}

bool find(const int64_t sessionStart, uint16_t& forwardPages) {
  if (!validStart(sessionStart) || !Storage.exists(PATH)) return false;
  HalFile file = Storage.open(PATH);
  if (!file) return false;
  uint8_t version = 0;
  if (file.read(&version, 1) != 1 || version != VERSION) {
    file.close();
    return false;
  }
  const auto start = static_cast<uint32_t>(sessionStart);
  // Full reads are whole records; a partial record at the end is ignored.
  uint8_t chunk[RECORD_SIZE * 16];
  bool found = false;
  while (true) {
    const int count = file.read(chunk, sizeof(chunk));
    if (count <= 0) break;
    const size_t records = static_cast<size_t>(count) / RECORD_SIZE;
    for (size_t i = 0; i < records; ++i) {
      const uint8_t* record = chunk + i * RECORD_SIZE;
      if (readU32(record) != start) continue;
      forwardPages = static_cast<uint16_t>(record[4] | record[5] << 8);
      found = true;
    }
    if (static_cast<size_t>(count) < sizeof(chunk)) break;
  }
  file.close();
  return found;
}

void Cursor::open() {
  close();
  mode = Mode::EMPTY;
  records = chunkFirst = chunkCount = next = 0;
  floor = 0;
  runCount = 0;
  mixedHead = false;
  if (!Storage.exists(PATH)) return;
  file = Storage.open(PATH);
  uint8_t version = 0;
  if (!file || file.read(&version, 1) != 1) {
    // find() tries again on each call; the cursor does the same through it.
    close();
    mode = Mode::FALLBACK;
    return;
  }
  if (version != VERSION) {
    file.close();
    return;
  }
  // One pass to split the records into runs of rising starts. Full reads are
  // whole records; a partial record at the end is ignored, as in find().
  uint32_t previous = 0;
  while (true) {
    const int count = file.read(chunk, sizeof(chunk));
    if (count < 0) {
      file.close();
      mode = Mode::FALLBACK;
      return;
    }
    const size_t inChunk = static_cast<size_t>(count) / RECORD_SIZE;
    for (size_t i = 0; i < inChunk; ++i) {
      const uint32_t start = readU32(chunk + i * RECORD_SIZE);
      if (records == 0 || start <= previous) {
        if (runCount == MAX_RUNS) {
          // Fold the two oldest runs into one unsorted head; find() reads it.
          if (runs[1].minStart < runs[0].minStart) runs[0].minStart = runs[1].minStart;
          if (runs[1].maxStart > runs[0].maxStart) runs[0].maxStart = runs[1].maxStart;
          for (size_t run = 1; run + 1 < MAX_RUNS; ++run) runs[run] = runs[run + 1];
          --runCount;
          mixedHead = true;
        }
        runs[runCount++] = {records, start, start};
      } else {
        runs[runCount - 1].maxStart = start;
      }
      previous = start;
      ++records;
    }
    if (static_cast<size_t>(count) < sizeof(chunk)) break;
  }
  mode = Mode::INDEXED;
}

void Cursor::close() {
  if (file) file.close();
  mode = Mode::CLOSED;
}

uint32_t Cursor::runEnd(const size_t run) const { return run + 1 < runCount ? runs[run + 1].first : records; }

bool Cursor::readRecord(const uint32_t index, uint32_t& start, uint16_t& pages) {
  if (index < chunkFirst || index >= chunkFirst + chunkCount) {
    const uint32_t left = records - index;
    const uint32_t count = left < CHUNK_RECORDS ? left : static_cast<uint32_t>(CHUNK_RECORDS);
    const size_t bytes = count * RECORD_SIZE;
    chunkCount = 0;
    if (index >= records || !file.seek(1 + size_t{index} * RECORD_SIZE) ||
        file.read(chunk, bytes) != static_cast<int>(bytes)) {
      return false;
    }
    chunkFirst = index;
    chunkCount = count;
  }
  const uint8_t* record = chunk + (index - chunkFirst) * RECORD_SIZE;
  start = readU32(record);
  pages = static_cast<uint16_t>(record[4] | record[5] << 8);
  return true;
}

// Reads run forward from the cursor; every record before it is below start.
// Leaves the cursor on the first record not below start.
bool Cursor::scan(const size_t run, const uint32_t start, uint16_t& pages, bool& found) {
  const uint32_t end = runEnd(run);
  uint32_t at = next;
  for (; at < end; ++at) {
    uint32_t recordStart = 0;
    uint16_t recordPages = 0;
    if (!readRecord(at, recordStart, recordPages)) return false;
    if (recordStart < start) {
      floor = uint64_t{recordStart} + 1;
      continue;
    }
    found = recordStart == start;
    if (found) pages = recordPages;
    break;
  }
  next = at;
  return true;
}

// Binary search in one run; the cursor stays where it is.
bool Cursor::search(const size_t run, const uint32_t start, uint32_t& index, uint16_t& pages, bool& found) {
  uint32_t low = runs[run].first;
  uint32_t high = runEnd(run);
  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;
    uint32_t recordStart = 0;
    uint16_t recordPages = 0;
    if (!readRecord(middle, recordStart, recordPages)) return false;
    if (recordStart == start) {
      index = middle;
      pages = recordPages;
      found = true;
      return true;
    }
    if (recordStart < start) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return true;
}

bool Cursor::fallBack(const int64_t sessionStart, uint16_t& forwardPages) {
  LOG_ERR("RSP", "Failed to read the page sidecar, using full reads");
  file.close();
  mode = Mode::FALLBACK;
  return PageSidecar::find(sessionStart, forwardPages);
}

bool Cursor::find(const int64_t sessionStart, uint16_t& forwardPages) {
  if (!validStart(sessionStart)) return false;
  if (mode == Mode::FALLBACK) return PageSidecar::find(sessionStart, forwardPages);
  if (mode != Mode::INDEXED) return false;
  const auto start = static_cast<uint32_t>(sessionStart);
  // Newest run first: the first run that holds start holds its last record.
  for (size_t run = runCount; run-- > 0;) {
    if (start < runs[run].minStart || start > runs[run].maxStart) continue;
    // No later run holds start, so find() gives the last record of the head.
    if (run == 0 && mixedHead) return PageSidecar::find(sessionStart, forwardPages);
    bool found = false;
    uint16_t pages = 0;
    const bool inOrder = next >= runs[run].first && next < runEnd(run) && (next == runs[run].first || start >= floor);
    if (inOrder) {
      if (!scan(run, start, pages, found)) return fallBack(sessionStart, forwardPages);
    } else {
      uint32_t index = 0;
      if (!search(run, start, index, pages, found)) return fallBack(sessionStart, forwardPages);
      if (found && index > next) {
        next = index;
        floor = start;  // the run rises, so every record before index is below start
      }
    }
    if (found) {
      forwardPages = pages;
      return true;
    }
  }
  return false;
}

}  // namespace PageSidecar

#endif
