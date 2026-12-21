#pragma once

#if CROSSMX_READING_STATS

#include <cmath>
#include <cstddef>
#include <cstdint>

// The clock log: how far the clock drifts and how fast the battery drains, one JSON object per line on the
// SD card. The format is in drift-log.md. The file names stay private to DriftLog.cpp, so nothing can upload
// the log by accident. The caller (ClockLog.h) decides whether to log at all.
namespace driftLog {

constexpr int FORMAT = 1;                     // "v" in every line; bump it when a field changes its meaning
constexpr size_t MAX_FILE_BYTES = 64 * 1024;  // of the current file; the one older file adds as much
constexpr size_t MAX_LINE = 384;              // with the newline and the terminating null
constexpr uint8_t MAX_ENTRIES = 4;            // one wake: the wake, a sync, a retry and the next sleep
constexpr size_t MAX_VERSION_BYTES = 96;      // a longer firmware version is cut; dev builds end in the commit hash

enum class Event : uint8_t { Sleep, Wake, Sync };

// What the device measured. Unknown values are left out of the line.
struct Reading {
  int64_t deviceTime = 0;  // UTC epoch; for a sync, taken before the clock is corrected
  bool batteryKnown = false;
  uint8_t percent = 0;
  uint16_t millivolts = 0;    // 0: unknown
  float celsius = NAN;        // chip temperature
  uint32_t slowClockCal = 0;  // slow-clock calibration value; 0: unknown
};

// What the rates are measured from. Keep it in memory that lives as long as the clock runs (RTC memory) and
// reset it to State{} when the clock lost its time: a drift across a power loss means nothing.
struct State {
  int64_t lastSync = 0;  // real time the clock was last set to; 0: none
  int64_t sleepAt = 0;   // device time of the sleep that has not ended yet; 0: none
  bool sleepBatteryKnown = false;
  uint8_t sleepPercent = 0;
};

// One line of the log. NAN and the has* flags mean unknown.
struct Entry {
  Event event = Event::Sleep;
  Reading reading;
  float hoursSinceSync = NAN;  // by the device clock
  // Sync only.
  int64_t realTime = 0;
  bool hasDrift = false;     // false for the first sync: there was no right time to drift from
  int64_t driftSeconds = 0;  // real minus device time; positive: the device clock is slow
  float driftPerHour = NAN;  // minutes
  // Wake only.
  bool hasBatteryUsed = false;
  int8_t batteryUsed = 0;      // percent used in the sleep; negative: it charged
  float batteryPerHour = NAN;  // percent
};

// NAN when no time passed.
float driftMinutesPerHour(int64_t driftSeconds, int64_t elapsedSeconds);
float batteryPercentPerHour(int percentUsed, int64_t elapsedSeconds);

// Build the entry and move state on.
Entry sleepStart(const Reading& reading, State& state);
Entry wake(const Reading& reading, State& state);
Entry sync(const Reading& reading, int64_t realTime, State& state);

// One line with its newline. Returns its length, or 0 when it does not fit.
size_t format(const Entry& entry, char* out, size_t size);
// False for a broken line or another FORMAT. The firmware version is not read back.
bool parse(const char* line, size_t length, Entry& out);

// The entries of one wake, collected in memory for one write. A Wi-Fi screen can restart the device with the
// radio still on: unwritten entries must live through that restart, beside State.
struct Batch {
  Entry entries[MAX_ENTRIES];
  uint8_t count = 0;
  bool add(const Entry& entry);  // false when full
};

enum class WriteResult : uint8_t { Written, Empty, RadioOn, Failed };

// Appends the batch in one SD write and empties it. RadioOn and Failed keep the batch, so the call can be
// repeated; only when the card fails while closing the file can that log a line twice. A full file replaces
// the older one first.
WriteResult write(Batch& batch);

// The last sync and the last sleep, for the Clock screen. A sleep without its wake line (a battery cut) has no
// battery values.
struct Summary {
  bool hasSync = false;
  int64_t lastSync = 0;  // real time
  bool hasDrift = false;
  int64_t driftSeconds = 0;
  float driftPerHour = NAN;  // minutes
  bool hasBatteryUsed = false;
  int8_t batteryUsed = 0;
  float batteryPerHour = NAN;  // percent

  void feed(const Entry& entry);  // oldest first
};

// Reads both files, up to 2 * MAX_FILE_BYTES. No log gives an empty summary and true; false on a read error.
bool load(Summary& out);

}  // namespace driftLog

#endif
