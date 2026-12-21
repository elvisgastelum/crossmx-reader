#if CROSSMX_READING_STATS

#include "DriftLog.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
constexpr char PATH[] = "/.crosspoint/clock_drift.jsonl";
constexpr char OLDER_PATH[] = "/.crosspoint/clock_drift_old.jsonl";

constexpr size_t LOAD_BUFFER = 512;
static_assert(LOAD_BUFFER >= driftLog::MAX_LINE, "load() must hold a whole line");

float hoursSince(const int64_t deviceTime, const int64_t lastSync) {
  if (lastSync == 0 || deviceTime < lastSync) return NAN;
  return static_cast<float>(deviceTime - lastSync) / 3600.0f;
}

// Rounded as a float, so that ArduinoJson prints 3 and 31.4 rather than 3.0 or 31.39999.
float rounded(const float value, const float scale) { return roundf(value * scale) / scale; }

void setRounded(JsonDocument& doc, const char* key, const float value, const float scale) {
  if (std::isfinite(value)) doc[key] = rounded(value, scale);
}

const char* eventName(const driftLog::Event event) {
  switch (event) {
    case driftLog::Event::Sleep:
      return "sleep";
    case driftLog::Event::Wake:
      return "wake";
    case driftLog::Event::Sync:
      return "sync";
  }
  return "sleep";
}

bool eventFromName(const char* name, driftLog::Event& out) {
  if (strcmp(name, "sleep") == 0) {
    out = driftLog::Event::Sleep;
  } else if (strcmp(name, "wake") == 0) {
    out = driftLog::Event::Wake;
  } else if (strcmp(name, "sync") == 0) {
    out = driftLog::Event::Sync;
  } else {
    return false;
  }
  return true;
}

float readFloat(JsonVariantConst value) {
  if (!value.is<float>()) return NAN;
  const float number = value.as<float>();
  return std::isfinite(number) ? number : NAN;
}

// Feeds every line of one file to the summary. A line that fills the whole buffer is skipped.
bool loadFile(const char* path, char* buffer, driftLog::Summary& out) {
  if (!Storage.exists(path)) return true;
  HalFile file = Storage.open(path);
  if (!file) return false;

  const auto feedLine = [&out](const char* line, const size_t length) {
    driftLog::Entry entry;
    if (driftLog::parse(line, length, entry)) out.feed(entry);
  };

  size_t filled = 0;
  bool skipping = false;
  while (true) {
    const int got = file.read(buffer + filled, LOAD_BUFFER - filled);
    if (got < 0) {
      file.close();
      return false;
    }
    if (got == 0) break;
    filled += got;

    size_t start = 0;
    while (const void* newline = memchr(buffer + start, '\n', filled - start)) {
      const size_t end = static_cast<const char*>(newline) - buffer;
      if (!skipping) feedLine(buffer + start, end - start);
      skipping = false;
      start = end + 1;
    }
    if (skipping) {
      filled = 0;
    } else if (start == 0 && filled == LOAD_BUFFER) {
      skipping = true;
      filled = 0;
    } else {
      filled -= start;
      memmove(buffer, buffer + start, filled);
    }
  }
  if (!skipping && filled > 0) feedLine(buffer, filled);
  file.close();
  return true;
}
}  // namespace

float driftLog::driftMinutesPerHour(const int64_t driftSeconds, const int64_t elapsedSeconds) {
  if (elapsedSeconds <= 0) return NAN;
  return static_cast<float>(driftSeconds) * 60.0f / static_cast<float>(elapsedSeconds);
}

float driftLog::batteryPercentPerHour(const int percentUsed, const int64_t elapsedSeconds) {
  if (elapsedSeconds <= 0) return NAN;
  return static_cast<float>(percentUsed) * 3600.0f / static_cast<float>(elapsedSeconds);
}

driftLog::Entry driftLog::sleepStart(const Reading& reading, State& state) {
  Entry entry;
  entry.event = Event::Sleep;
  entry.reading = reading;
  entry.hoursSinceSync = hoursSince(reading.deviceTime, state.lastSync);
  state.sleepAt = reading.deviceTime;
  state.sleepBatteryKnown = reading.batteryKnown;
  state.sleepPercent = reading.percent;
  return entry;
}

driftLog::Entry driftLog::wake(const Reading& reading, State& state) {
  Entry entry;
  entry.event = Event::Wake;
  entry.reading = reading;
  entry.hoursSinceSync = hoursSince(reading.deviceTime, state.lastSync);
  if (state.sleepAt != 0 && state.sleepBatteryKnown && reading.batteryKnown) {
    const int used = static_cast<int>(state.sleepPercent) - static_cast<int>(reading.percent);
    entry.hasBatteryUsed = true;
    entry.batteryUsed = static_cast<int8_t>(used);
    entry.batteryPerHour = batteryPercentPerHour(used, reading.deviceTime - state.sleepAt);
  }
  state.sleepAt = 0;
  state.sleepBatteryKnown = false;
  state.sleepPercent = 0;
  return entry;
}

driftLog::Entry driftLog::sync(const Reading& reading, const int64_t realTime, State& state) {
  Entry entry;
  entry.event = Event::Sync;
  entry.reading = reading;
  entry.realTime = realTime;
  entry.hoursSinceSync = hoursSince(reading.deviceTime, state.lastSync);
  if (state.lastSync != 0) {
    entry.hasDrift = true;
    entry.driftSeconds = realTime - reading.deviceTime;
    entry.driftPerHour = driftMinutesPerHour(entry.driftSeconds, reading.deviceTime - state.lastSync);
  }
  state.lastSync = realTime;
  return entry;
}

size_t driftLog::format(const Entry& entry, char* out, const size_t size) {
  JsonDocument doc;
  doc["v"] = FORMAT;
  doc["ev"] = eventName(entry.event);
  doc["dev"] = entry.reading.deviceTime;
  setRounded(doc, "since_h", entry.hoursSinceSync, 1000.0f);
  if (entry.event == Event::Sync) {
    doc["real"] = entry.realTime;
    if (entry.hasDrift) doc["drift_s"] = entry.driftSeconds;
    setRounded(doc, "drift_min_h", entry.driftPerHour, 1000.0f);
  }
  if (entry.reading.batteryKnown) doc["bat"] = entry.reading.percent;
  if (entry.reading.millivolts != 0) doc["mv"] = entry.reading.millivolts;
  setRounded(doc, "temp", entry.reading.celsius, 10.0f);
  if (entry.reading.slowClockCal != 0) doc["cal"] = entry.reading.slowClockCal;
  if (entry.event == Event::Wake) {
    if (entry.hasBatteryUsed) doc["bat_used"] = entry.batteryUsed;
    setRounded(doc, "bat_h", entry.batteryPerHour, 1000.0f);
  }
  char version[MAX_VERSION_BYTES];
  snprintf(version, sizeof(version), "%.*s", static_cast<int>(MAX_VERSION_BYTES - 1), CROSSPOINT_VERSION);
  doc["fw"] = static_cast<const char*>(version);

  if (doc.overflowed()) return 0;
  const size_t length = measureJson(doc);
  if (length + 2 > size) return 0;
  serializeJson(doc, out, size);
  out[length] = '\n';
  out[length + 1] = '\0';
  return length + 1;
}

bool driftLog::parse(const char* line, const size_t length, Entry& out) {
  JsonDocument doc;
  if (deserializeJson(doc, line, length, DeserializationOption::NestingLimit(1))) return false;
  if (!doc.is<JsonObjectConst>()) return false;
  if (!doc["v"].is<int>() || doc["v"].as<int>() != driftLog::FORMAT) return false;
  if (!doc["ev"].is<const char*>() || !doc["dev"].is<int64_t>()) return false;

  driftLog::Entry entry;
  if (!eventFromName(doc["ev"].as<const char*>(), entry.event)) return false;
  entry.reading.deviceTime = doc["dev"].as<int64_t>();
  entry.hoursSinceSync = readFloat(doc["since_h"]);

  if (doc["bat"].is<uint8_t>()) {
    entry.reading.batteryKnown = true;
    entry.reading.percent = doc["bat"].as<uint8_t>();
  }
  if (doc["mv"].is<uint16_t>()) entry.reading.millivolts = doc["mv"].as<uint16_t>();
  entry.reading.celsius = readFloat(doc["temp"]);
  if (doc["cal"].is<uint32_t>()) entry.reading.slowClockCal = doc["cal"].as<uint32_t>();

  if (entry.event == driftLog::Event::Sync) {
    if (!doc["real"].is<int64_t>()) return false;
    entry.realTime = doc["real"].as<int64_t>();
    if (doc["drift_s"].is<int64_t>()) {
      entry.hasDrift = true;
      entry.driftSeconds = doc["drift_s"].as<int64_t>();
    }
    entry.driftPerHour = readFloat(doc["drift_min_h"]);
  } else if (entry.event == driftLog::Event::Wake) {
    if (doc["bat_used"].is<int8_t>()) {
      entry.hasBatteryUsed = true;
      entry.batteryUsed = doc["bat_used"].as<int8_t>();
    }
    entry.batteryPerHour = readFloat(doc["bat_h"]);
  }
  out = entry;
  return true;
}

bool driftLog::Batch::add(const Entry& entry) {
  if (count >= MAX_ENTRIES) return false;
  entries[count++] = entry;
  return true;
}

void driftLog::Summary::feed(const Entry& entry) {
  if (entry.event == Event::Sync) {
    hasSync = true;
    lastSync = entry.realTime;
    hasDrift = entry.hasDrift;
    driftSeconds = entry.hasDrift ? entry.driftSeconds : 0;
    driftPerHour = entry.hasDrift ? entry.driftPerHour : NAN;
  } else {
    // A sleep starts a new measure, which only its wake can fill: after a battery cut there is none.
    hasBatteryUsed = entry.hasBatteryUsed;
    batteryUsed = entry.hasBatteryUsed ? entry.batteryUsed : 0;
    batteryPerHour = entry.hasBatteryUsed ? entry.batteryPerHour : NAN;
  }
}

driftLog::WriteResult driftLog::write(Batch& batch) {
  if (batch.count == 0) return WriteResult::Empty;
  if (WiFi.getMode() != WIFI_MODE_NULL) return WriteResult::RadioOn;

  // One spare byte in front for a newline that ends an unfinished line already in the log.
  const auto buffer = makeUniqueNoThrow<char[]>(MAX_ENTRIES * MAX_LINE + 2);
  if (!buffer) return WriteResult::Failed;
  char* data = buffer.get() + 1;
  size_t length = 0;
  for (uint8_t i = 0; i < batch.count; ++i) {
    const size_t got = format(batch.entries[i], data + length, MAX_LINE);
    if (got == 0) {
      LOG_ERR("DRIFT", "An entry does not fit in a line");
      return WriteResult::Failed;
    }
    length += got;
  }

  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_RDWR | O_CREAT | O_APPEND);
  if (!file) {
    LOG_ERR("DRIFT", "Cannot open %s", PATH);
    return WriteResult::Failed;
  }
  size_t sizeBefore = file.size();
  char last = '\n';
  if (sizeBefore > 0 && !(file.seek(sizeBefore - 1) && file.read(&last, 1) == 1)) {
    file.close();
    LOG_ERR("DRIFT", "Cannot read the end of %s", PATH);
    return WriteResult::Failed;
  }
  bool prefix = last != '\n';

  if (sizeBefore > 0 && sizeBefore + length + (prefix ? 1 : 0) > MAX_FILE_BYTES) {
    const bool closed = file.close();
    const bool rotated =
        closed && (!Storage.exists(OLDER_PATH) || Storage.remove(OLDER_PATH)) && Storage.rename(PATH, OLDER_PATH);
    if (!rotated) {
      LOG_ERR("DRIFT", "Cannot replace %s", OLDER_PATH);
      return WriteResult::Failed;
    }
    file = Storage.open(PATH, O_RDWR | O_CREAT | O_APPEND);
    if (!file) {
      LOG_ERR("DRIFT", "Cannot open %s", PATH);
      return WriteResult::Failed;
    }
    sizeBefore = 0;
    prefix = false;
  }

  if (prefix) {
    *--data = '\n';
    ++length;
  }
  const bool written = file.write(data, length) == length;
  // A partial line would swallow the next entry appended after it.
  if (!written) file.truncate(sizeBefore);
  const bool closed = file.close();
  if (!written || !closed) {
    LOG_ERR("DRIFT", "Cannot append to %s", PATH);
    return WriteResult::Failed;
  }
  batch.count = 0;
  return WriteResult::Written;
}

bool driftLog::load(Summary& out) {
  out = Summary{};
  const auto buffer = makeUniqueNoThrow<char[]>(LOAD_BUFFER);
  if (!buffer) return false;
  return loadFile(OLDER_PATH, buffer.get(), out) && loadFile(PATH, buffer.get(), out);
}

#endif
