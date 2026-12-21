#include <ArduinoJson.h>
#include <HalStorage.h>
#include <WiFi.h>
#include <gtest/gtest.h>

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "DriftLog.h"

using namespace driftLog;

namespace {

// The file names are private to DriftLog.cpp, so the test spells them out.
constexpr char CURRENT[] = "/.crosspoint/clock_drift.jsonl";
constexpr char OLDER[] = "/.crosspoint/clock_drift_old.jsonl";

constexpr int64_t T13 = 1797512400;  // 13:00 UTC: T13 % 86400 == 13 * 3600
constexpr int64_t T14 = T13 + 3600;

class DriftLogTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::resetCut();
    fake::wifiMode = WIFI_MODE_NULL;
  }
};

Reading reading(const int64_t deviceTime, const int percent = -1, const uint16_t mv = 0, const float celsius = NAN,
                const uint32_t cal = 0) {
  Reading r;
  r.deviceTime = deviceTime;
  r.batteryKnown = percent >= 0;
  r.percent = static_cast<uint8_t>(percent < 0 ? 0 : percent);
  r.millivolts = mv;
  r.celsius = celsius;
  r.slowClockCal = cal;
  return r;
}

// Both unknown (NAN), or equal.
void expectSame(const float a, const float b) {
  if (std::isnan(b)) {
    EXPECT_TRUE(std::isnan(a));
  } else {
    EXPECT_FLOAT_EQ(a, b);
  }
}

std::string fmt(const Entry& entry) {
  char buf[MAX_LINE];
  const size_t n = format(entry, buf, sizeof(buf));
  EXPECT_GT(n, 0u);
  return std::string(buf, n);
}

std::string batchText(const Batch& batch) {
  std::string out;
  for (uint8_t i = 0; i < batch.count; i++) out += fmt(batch.entries[i]);
  return out;
}

std::set<std::string> keysOf(const std::string& line) {
  JsonDocument doc;
  EXPECT_FALSE(deserializeJson(doc, line));
  std::set<std::string> keys;
  for (JsonPair kv : doc.as<JsonObject>()) keys.insert(kv.key().c_str());
  return keys;
}

bool parseLine(const std::string& line, Entry& out) {
  size_t n = line.size();
  if (n && line[n - 1] == '\n') n--;
  return parse(line.c_str(), n, out);
}

// Three entries with every reading set: sleep, wake, sync.
Batch threeEntries() {
  State state;
  state.lastSync = T13;
  Batch batch;
  batch.add(sleepStart(reading(T13, 67, 3980, 31.4f, 150123), state));
  batch.add(wake(reading(T14, 66, 3960, 31.4f, 150200), state));
  batch.add(sync(reading(T14, 66, 3960, 31.4f, 150200), T14 + 180, state));
  return batch;
}

// Distinct lines that end in a newline, together exactly `size` bytes.
std::string filler(const size_t size, const char* tag) {
  std::string out;
  int i = 0;
  while (out.size() < size) {
    char head[48];
    snprintf(head, sizeof(head), "%s-%04d-", tag, i++);
    std::string line = std::string(head) + std::string(60, 'x') + "\n";
    const size_t left = size - out.size();
    if (line.size() > left) line = std::string(left - 1, 'y') + "\n";
    out += line;
  }
  return out;
}

std::vector<std::string> linesOf(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) out.push_back(line);
  return out;
}

size_t driftFiles() {
  size_t n = 0;
  for (const auto& file : fake::files) n += file.first.find("clock_drift") != std::string::npos;
  return n;
}

size_t countOf(const std::vector<std::string>& lines, const std::string& line) {
  size_t n = 0;
  for (const auto& l : lines) n += l == line;
  return n;
}

}  // namespace

TEST_F(DriftLogTest, OwnerExample) {
  State state;
  state.lastSync = T13;
  const Entry sleepEntry = sleepStart(reading(T13, 67), state);
  EXPECT_EQ(state.sleepAt, T13);
  const Entry wakeEntry = wake(reading(T14, 66), state);
  EXPECT_TRUE(wakeEntry.hasBatteryUsed);
  EXPECT_EQ(wakeEntry.batteryUsed, 1);
  EXPECT_FLOAT_EQ(wakeEntry.batteryPerHour, 1.0f);
  EXPECT_FLOAT_EQ(wakeEntry.hoursSinceSync, 1.0f);
  const Entry syncEntry = sync(reading(T14), T14 + 180, state);
  EXPECT_TRUE(syncEntry.hasDrift);
  EXPECT_EQ(syncEntry.driftSeconds, 180);
  EXPECT_FLOAT_EQ(syncEntry.driftPerHour, 3.0f);
  EXPECT_FLOAT_EQ(syncEntry.hoursSinceSync, 1.0f);
  EXPECT_FLOAT_EQ(driftMinutesPerHour(180, 3600), 3.0f);
  EXPECT_FLOAT_EQ(batteryPercentPerHour(1, 3600), 1.0f);
  EXPECT_EQ(state.lastSync, T14 + 180);
  EXPECT_EQ(state.sleepAt, 0);

  Batch batch;
  batch.add(sleepEntry);
  batch.add(wakeEntry);
  batch.add(syncEntry);
  ASSERT_EQ(write(batch), WriteResult::Written);

  Summary summary;
  ASSERT_TRUE(load(summary));
  EXPECT_TRUE(summary.hasSync);
  EXPECT_EQ(summary.lastSync, T14 + 180);
  EXPECT_TRUE(summary.hasDrift);
  EXPECT_EQ(summary.driftSeconds, 180);
  EXPECT_FLOAT_EQ(summary.driftPerHour, 3.0f);
  EXPECT_TRUE(summary.hasBatteryUsed);
  EXPECT_EQ(summary.batteryUsed, 1);
  EXPECT_FLOAT_EQ(summary.batteryPerHour, 1.0f);
}

TEST_F(DriftLogTest, ExactLineText) {
  const Batch batch = threeEntries();
  ASSERT_EQ(batch.count, 3);
  const std::string base = "{\"v\":1,\"ev\":\"";
  EXPECT_EQ(fmt(batch.entries[0]), base +
                                       "sleep\",\"dev\":1797512400,\"since_h\":0,\"bat\":67,\"mv\":3980,"
                                       "\"temp\":31.4,\"cal\":150123,\"fw\":\"" CROSSPOINT_VERSION "\"}\n");
  EXPECT_EQ(fmt(batch.entries[1]), base +
                                       "wake\",\"dev\":1797516000,\"since_h\":1,\"bat\":66,\"mv\":3960,"
                                       "\"temp\":31.4,\"cal\":150200,\"bat_used\":1,\"bat_h\":1,"
                                       "\"fw\":\"" CROSSPOINT_VERSION "\"}\n");
  EXPECT_EQ(fmt(batch.entries[2]), base +
                                       "sync\",\"dev\":1797516000,\"since_h\":1,\"real\":1797516180,"
                                       "\"drift_s\":180,\"drift_min_h\":3,\"bat\":66,\"mv\":3960,"
                                       "\"temp\":31.4,\"cal\":150200,\"fw\":\"" CROSSPOINT_VERSION "\"}\n");
}

TEST_F(DriftLogTest, DriftSinceOlderSyncAndSign) {
  State state;
  state.lastSync = T13;
  const Entry slow = sync(reading(T13 + 3 * 3600), T13 + 3 * 3600 + 540, state);
  EXPECT_FLOAT_EQ(slow.hoursSinceSync, 3.0f);
  EXPECT_EQ(slow.driftSeconds, 540);
  EXPECT_FLOAT_EQ(slow.driftPerHour, 3.0f);  // 9 min over 3 h

  State fast;
  fast.lastSync = T13;
  const Entry quick = sync(reading(T13 + 3 * 3600), T13 + 3 * 3600 - 90, fast);
  EXPECT_EQ(quick.driftSeconds, -90);
  EXPECT_FLOAT_EQ(quick.driftPerHour, -0.5f);
  EXPECT_NE(fmt(quick).find("\"drift_s\":-90,\"drift_min_h\":-0.5,"), std::string::npos);

  // 3700 s is 1.02777.. h and 100 s is 1.6216.. min/h: three decimals in the line.
  State rounding;
  rounding.lastSync = T13;
  const std::string line = fmt(sync(reading(T13 + 3700), T13 + 3800, rounding));
  EXPECT_NE(line.find("\"since_h\":1.028,"), std::string::npos) << line;
  EXPECT_NE(line.find("\"drift_min_h\":1.622,"), std::string::npos) << line;
}

TEST_F(DriftLogTest, FirstSyncAndNonPositiveElapsed) {
  State state;
  const Entry first = sync(reading(T13), T13 + 500, state);
  EXPECT_FALSE(first.hasDrift);
  EXPECT_EQ(state.lastSync, T13 + 500);
  const auto keys = keysOf(fmt(first));
  EXPECT_EQ(keys.count("since_h"), 0u);
  EXPECT_EQ(keys.count("drift_s"), 0u);
  EXPECT_EQ(keys.count("drift_min_h"), 0u);
  EXPECT_EQ(keys.count("real"), 1u);

  const Entry second = sync(reading(T14 + 500), T14 + 560, state);
  EXPECT_TRUE(second.hasDrift);
  EXPECT_EQ(second.driftSeconds, 60);

  EXPECT_TRUE(std::isnan(driftMinutesPerHour(60, 0)));
  EXPECT_TRUE(std::isnan(driftMinutesPerHour(60, -5)));
  EXPECT_TRUE(std::isnan(batteryPercentPerHour(1, 0)));
  EXPECT_TRUE(std::isnan(batteryPercentPerHour(1, -5)));

  // A drift without a rate, and a battery use without a rate: the rate keys are absent.
  Entry noRate;
  noRate.event = Event::Sync;
  noRate.reading = reading(T13);
  noRate.realTime = T13 + 5;
  noRate.hasDrift = true;
  noRate.driftSeconds = 5;
  const auto syncKeys = keysOf(fmt(noRate));
  EXPECT_EQ(syncKeys.count("drift_s"), 1u);
  EXPECT_EQ(syncKeys.count("drift_min_h"), 0u);
  Entry noBatRate;
  noBatRate.event = Event::Wake;
  noBatRate.reading = reading(T13);
  noBatRate.hasBatteryUsed = true;
  noBatRate.batteryUsed = 2;
  const auto wakeKeys = keysOf(fmt(noBatRate));
  EXPECT_EQ(wakeKeys.count("bat_used"), 1u);
  EXPECT_EQ(wakeKeys.count("bat_h"), 0u);

  // The device time is before the last sync: no hours since it.
  State early;
  early.lastSync = T14;
  const Entry before = sync(reading(T13), T13 + 10, early);
  EXPECT_TRUE(std::isnan(before.hoursSinceSync));
  const auto beforeKeys = keysOf(fmt(before));
  EXPECT_EQ(beforeKeys.count("since_h"), 0u);
  EXPECT_EQ(beforeKeys.count("drift_min_h"), 0u);
}

TEST_F(DriftLogTest, Battery) {
  {
    State state;  // unknown at sleep
    sleepStart(reading(T13), state);
    EXPECT_FALSE(wake(reading(T14, 66), state).hasBatteryUsed);
  }
  {
    State state;  // unknown at wake
    sleepStart(reading(T13, 67), state);
    const Entry entry = wake(reading(T14), state);
    EXPECT_FALSE(entry.hasBatteryUsed);
    const auto keys = keysOf(fmt(entry));
    EXPECT_EQ(keys.count("bat_used"), 0u);
    EXPECT_EQ(keys.count("bat_h"), 0u);
  }
  {
    State state;  // charging
    sleepStart(reading(T13, 50), state);
    const Entry entry = wake(reading(T14, 55), state);
    EXPECT_TRUE(entry.hasBatteryUsed);
    EXPECT_EQ(entry.batteryUsed, -5);
    EXPECT_FLOAT_EQ(entry.batteryPerHour, -5.0f);
    EXPECT_NE(fmt(entry).find("\"bat_used\":-5,\"bat_h\":-5,"), std::string::npos);
  }
  {
    State state;  // a wake without a sleep
    state.lastSync = T13;
    EXPECT_FALSE(wake(reading(T14, 66), state).hasBatteryUsed);
  }
  {
    State state;  // the second wake after one sleep
    sleepStart(reading(T13, 67), state);
    EXPECT_TRUE(wake(reading(T14, 66), state).hasBatteryUsed);
    EXPECT_FALSE(wake(reading(T14 + 60, 65), state).hasBatteryUsed);
  }
  {
    // Unknown readings are left out of the line.
    Entry entry;
    entry.event = Event::Sleep;
    entry.reading.deviceTime = T13;
    const std::string line = fmt(entry);
    EXPECT_EQ(keysOf(line), (std::set<std::string>{"v", "ev", "dev", "fw"}));
    JsonDocument doc;
    ASSERT_FALSE(deserializeJson(doc, line));
    EXPECT_EQ(doc["v"].as<int>(), 1);
    EXPECT_STREQ(doc["ev"] | "", "sleep");
    EXPECT_EQ(doc["dev"].as<int64_t>(), T13);
  }
}

TEST_F(DriftLogTest, FirmwareVersionInLine) {
  // The version comes from the compile definition.
  JsonDocument doc;
  Entry entry;
  entry.reading.deviceTime = T13;
  ASSERT_FALSE(deserializeJson(doc, fmt(entry)));
  EXPECT_STREQ(doc["fw"] | "", CROSSPOINT_VERSION);
}

TEST_F(DriftLogTest, FullKeyList) {
  const Batch batch = threeEntries();
  const auto sleepKeys = keysOf(fmt(batch.entries[0]));
  const auto wakeKeys = keysOf(fmt(batch.entries[1]));
  const auto syncKeys = keysOf(fmt(batch.entries[2]));
  EXPECT_EQ(sleepKeys, (std::set<std::string>{"v", "ev", "dev", "since_h", "bat", "mv", "temp", "cal", "fw"}));
  EXPECT_EQ(wakeKeys, (std::set<std::string>{"v", "ev", "dev", "since_h", "bat", "mv", "temp", "cal", "bat_used",
                                             "bat_h", "fw"}));
  EXPECT_EQ(syncKeys, (std::set<std::string>{"v", "ev", "dev", "since_h", "real", "drift_s", "drift_min_h", "bat", "mv",
                                             "temp", "cal", "fw"}));
  std::set<std::string> all = sleepKeys;
  all.insert(wakeKeys.begin(), wakeKeys.end());
  all.insert(syncKeys.begin(), syncKeys.end());
  EXPECT_EQ(all, (std::set<std::string>{"v", "ev", "dev", "since_h", "real", "drift_s", "drift_min_h", "bat", "mv",
                                        "temp", "cal", "bat_used", "bat_h", "fw"}));
}

TEST_F(DriftLogTest, ParseRoundTrip) {
  const Batch batch = threeEntries();
  for (uint8_t i = 0; i < batch.count; i++) {
    const Entry& in = batch.entries[i];
    Entry out;
    ASSERT_TRUE(parseLine(fmt(in), out)) << int(i);
    EXPECT_EQ(out.event, in.event);
    EXPECT_EQ(out.reading.deviceTime, in.reading.deviceTime);
    EXPECT_EQ(out.reading.batteryKnown, in.reading.batteryKnown);
    EXPECT_EQ(out.reading.percent, in.reading.percent);
    EXPECT_EQ(out.reading.millivolts, in.reading.millivolts);
    EXPECT_NEAR(out.reading.celsius, in.reading.celsius, 0.05f);
    EXPECT_EQ(out.reading.slowClockCal, in.reading.slowClockCal);
    expectSame(out.hoursSinceSync, in.hoursSinceSync);
    EXPECT_EQ(out.realTime, in.realTime);
    EXPECT_EQ(out.hasDrift, in.hasDrift);
    EXPECT_EQ(out.driftSeconds, in.driftSeconds);
    expectSame(out.driftPerHour, in.driftPerHour);
    EXPECT_EQ(out.hasBatteryUsed, in.hasBatteryUsed);
    EXPECT_EQ(out.batteryUsed, in.batteryUsed);
    expectSame(out.batteryPerHour, in.batteryPerHour);
  }

  // Unknown values come back unknown.
  Entry bare;
  bare.reading.deviceTime = T13;
  Entry back;
  ASSERT_TRUE(parseLine(fmt(bare), back));
  EXPECT_FALSE(back.reading.batteryKnown);
  EXPECT_TRUE(std::isnan(back.reading.celsius));
  EXPECT_TRUE(std::isnan(back.hoursSinceSync));
  EXPECT_FALSE(back.hasDrift);
  EXPECT_FALSE(back.hasBatteryUsed);
}

TEST_F(DriftLogTest, ParseRejects) {
  Entry out;
  EXPECT_FALSE(parseLine("this is not json", out));
  const std::string good = fmt(threeEntries().entries[2]);
  const std::string truncated = good.substr(0, good.size() / 2);
  EXPECT_FALSE(parseLine(truncated, out));
  EXPECT_FALSE(parseLine("{\"v\":2,\"ev\":\"sleep\",\"dev\":1}", out));
  EXPECT_FALSE(parseLine("{\"ev\":\"sleep\",\"dev\":1}", out));
  EXPECT_FALSE(parseLine("{\"v\":1,\"ev\":\"nap\",\"dev\":1}", out));
  EXPECT_FALSE(parseLine("{\"v\":1,\"ev\":\"sleep\"}", out));
  EXPECT_FALSE(parseLine("", out));
  EXPECT_TRUE(parseLine("{\"v\":1,\"ev\":\"sleep\",\"dev\":1}", out));
}

TEST_F(DriftLogTest, FormatBufferSize) {
  const Batch batch = threeEntries();
  for (uint8_t i = 0; i < batch.count; i++) {
    const std::string line = fmt(batch.entries[i]);
    char small[MAX_LINE];
    EXPECT_EQ(format(batch.entries[i], small, line.size() - 1), 0u);
    EXPECT_EQ(format(batch.entries[i], small, 1), 0u);
    EXPECT_EQ(format(batch.entries[i], small, 0), 0u);
  }
}

TEST_F(DriftLogTest, FormatStaysWithinMaxLine) {
  Entry entry;
  entry.reading.deviceTime = INT64_MAX;
  entry.reading.batteryKnown = true;
  entry.reading.percent = 255;
  entry.reading.millivolts = UINT16_MAX;
  entry.reading.slowClockCal = UINT32_MAX;
  entry.hoursSinceSync = FLT_MAX;
  entry.realTime = INT64_MIN;
  entry.hasDrift = true;
  entry.driftSeconds = INT64_MIN;
  entry.driftPerHour = -FLT_MAX;
  entry.hasBatteryUsed = true;
  entry.batteryUsed = -128;
  entry.batteryPerHour = FLT_MAX;
  for (const float celsius : {FLT_MAX, -FLT_MAX, INFINITY, -INFINITY, NAN}) {
    entry.reading.celsius = celsius;
    for (const Event event : {Event::Sleep, Event::Wake, Event::Sync}) {
      entry.event = event;
      char buf[MAX_LINE + 16];
      memset(buf, 0x5A, sizeof(buf));
      const size_t n = format(entry, buf, MAX_LINE);
      EXPECT_GT(n, 0u);
      EXPECT_LT(n - strlen(CROSSPOINT_VERSION) + MAX_VERSION_BYTES, MAX_LINE)
          << "no room for the longest firmware version";
      for (size_t i = MAX_LINE; i < sizeof(buf); i++) ASSERT_EQ(buf[i], 0x5A) << "wrote past the buffer";
      EXPECT_EQ(buf[n - 1], '\n');
    }
  }

  // Extremes through the builders: a huge elapsed time.
  State state;
  state.lastSync = 1;
  const Entry huge = sync(reading(INT64_MAX / 2, 100, UINT16_MAX, 1e30f, UINT32_MAX), -INT64_MAX / 2, state);
  char buf[MAX_LINE];
  EXPECT_LT(format(huge, buf, sizeof(buf)), MAX_LINE);
}

TEST_F(DriftLogTest, BatchAddWhenFull) {
  Batch batch;
  for (uint8_t i = 0; i < MAX_ENTRIES; i++) {
    Entry entry;
    entry.reading.deviceTime = 100 + i;
    EXPECT_TRUE(batch.add(entry));
  }
  Entry extra;
  extra.reading.deviceTime = 999;
  EXPECT_FALSE(batch.add(extra));
  EXPECT_EQ(batch.count, MAX_ENTRIES);
  for (uint8_t i = 0; i < MAX_ENTRIES; i++) EXPECT_EQ(batch.entries[i].reading.deviceTime, 100 + i);
}

TEST_F(DriftLogTest, OneWriteOneMutation) {
  const std::string before = "{\"v\":1,\"ev\":\"sleep\",\"dev\":5}\n";
  fake::add(CURRENT, before);
  Batch batch = threeEntries();
  const std::string text = batchText(batch);
  fake::resetCut();
  EXPECT_EQ(write(batch), WriteResult::Written);
  EXPECT_EQ(fake::mutations, 1);
  EXPECT_EQ(fake::contents(CURRENT), before + text);
  EXPECT_EQ(linesOf(fake::contents(CURRENT)).size(), 4u);
  EXPECT_EQ(batch.count, 0);
}

TEST_F(DriftLogTest, EmptyBatchWritesNothing) {
  Batch batch;
  EXPECT_EQ(write(batch), WriteResult::Empty);
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(driftFiles(), 0u);
}

TEST_F(DriftLogTest, RadioOnKeepsBatch) {
  fake::add(CURRENT, "");
  Batch batch = threeEntries();
  fake::resetCut();
  fake::wifiMode = WIFI_MODE_STA;
  EXPECT_EQ(write(batch), WriteResult::RadioOn);
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(batch.count, 3);
  EXPECT_EQ(fake::contents(CURRENT), "");
  fake::wifiMode = WIFI_MODE_NULL;
  EXPECT_EQ(write(batch), WriteResult::Written);
  EXPECT_EQ(batch.count, 0);
}

TEST_F(DriftLogTest, UnfinishedLastLine) {
  const std::string full =
      "{\"v\":1,\"ev\":\"sync\",\"dev\":10,\"real\":7000,\"since_h\":1,\"drift_s\":30,"
      "\"drift_min_h\":0.5,\"fw\":\"x\"}\n";
  const std::string torn = "{\"v\":1,\"ev\":\"sync\",\"dev\":20,\"real\":99999,\"drif";
  fake::add(CURRENT, full + torn);
  Batch batch;
  State state;
  sleepStart(reading(T13, 50), state);
  batch.add(wake(reading(T14, 49), state));
  const std::string line = fmt(batch.entries[0]);
  fake::resetCut();
  EXPECT_EQ(write(batch), WriteResult::Written);
  EXPECT_EQ(fake::mutations, 1);
  EXPECT_EQ(fake::contents(CURRENT), full + torn + "\n" + line);

  Summary summary;
  ASSERT_TRUE(load(summary));
  EXPECT_TRUE(summary.hasSync);
  EXPECT_EQ(summary.lastSync, 7000);  // the torn line is skipped
  EXPECT_TRUE(summary.hasDrift);
  EXPECT_EQ(summary.driftSeconds, 30);
  EXPECT_TRUE(summary.hasBatteryUsed);
  EXPECT_EQ(summary.batteryUsed, 1);
}

TEST_F(DriftLogTest, FailedWriteChangesNothing) {
  const std::string before = filler(300, "pre");
  for (const bool shortWrite : {true, false}) {
    fake::add(CURRENT, before);
    Batch batch = threeEntries();
    const std::string text = batchText(batch);
    fake::resetCut();
    if (shortWrite) {
      fake::shortWrite = 10;
    } else {
      fake::failWrite = 0;
    }
    EXPECT_EQ(write(batch), WriteResult::Failed) << shortWrite;
    EXPECT_EQ(fake::contents(CURRENT), before);
    EXPECT_EQ(batch.count, 3);
    fake::resetCut();
    EXPECT_EQ(write(batch), WriteResult::Written);
    EXPECT_EQ(fake::contents(CURRENT), before + text);  // no duplicate
    EXPECT_EQ(batch.count, 0);
  }
}

TEST_F(DriftLogTest, SizeLimitRotates) {
  const Batch proto = threeEntries();
  const std::string text = batchText(proto);

  {  // The batch fits exactly: appended.
    const std::string current = filler(MAX_FILE_BYTES - text.size(), "cur");
    fake::add(CURRENT, current);
    Batch batch = proto;
    EXPECT_EQ(write(batch), WriteResult::Written);
    EXPECT_EQ(fake::contents(CURRENT), current + text);
    EXPECT_EQ(fake::contents(CURRENT).size(), MAX_FILE_BYTES);
    EXPECT_EQ(fake::files.count(OLDER), 0u);
    EXPECT_LE(driftFiles(), 2u);
  }
  fake::reset();
  {  // One byte more: the full file becomes the older one.
    const std::string current = filler(MAX_FILE_BYTES - text.size() + 1, "cur");
    fake::add(CURRENT, current);
    fake::add(OLDER, "previous older\n");
    Batch batch = proto;
    EXPECT_EQ(write(batch), WriteResult::Written);
    EXPECT_EQ(fake::contents(OLDER), current);
    EXPECT_EQ(fake::contents(CURRENT), text);
    EXPECT_EQ(fake::contents(OLDER).find("previous older"), std::string::npos);
    EXPECT_LE(driftFiles(), 2u);
  }
}

TEST_F(DriftLogTest, PowerCutDuringRotation) {
  const Batch proto = threeEntries();
  const std::string text = batchText(proto);
  const std::string full = filler(MAX_FILE_BYTES - text.size() + 1, "cur");
  const auto batchLines = linesOf(text);
  int rounds = 0;
  for (const bool half : {false, true}) {
    for (int cut = 0; cut < 40; cut++) {
      fake::reset();
      fake::resetCut();
      fake::add(CURRENT, full);
      fake::add(OLDER, filler(500, "old"));
      Batch batch = proto;
      fake::cutAfter = cut;
      fake::cutHalf = half;
      const WriteResult first = write(batch);
      const bool hit = fake::dead;
      fake::resetCut();
      if (first != WriteResult::Written) {
        ASSERT_EQ(first, WriteResult::Failed) << cut << " " << half;
        ASSERT_EQ(batch.count, 3);
        ASSERT_EQ(write(batch), WriteResult::Written) << cut << " " << half;
      }
      EXPECT_EQ(batch.count, 0);

      const auto older = linesOf(fake::contents(OLDER));
      const auto current = linesOf(fake::contents(CURRENT));
      for (const auto& line : linesOf(full)) {
        EXPECT_GE(countOf(older, line) + countOf(current, line), 1u) << "lost a line at cut " << cut << " " << half;
      }
      for (const auto& line : batchLines) EXPECT_GE(countOf(current, line), 1u) << cut << " " << half;
      Summary summary;
      EXPECT_TRUE(load(summary)) << cut << " " << half;
      rounds++;
      if (!hit) break;  // the write finished before the cut
    }
  }
  EXPECT_GT(rounds, 4);
}

TEST_F(DriftLogTest, LoadNoFiles) {
  Summary summary;
  EXPECT_TRUE(load(summary));
  EXPECT_FALSE(summary.hasSync);
  EXPECT_FALSE(summary.hasDrift);
  EXPECT_FALSE(summary.hasBatteryUsed);
}

TEST_F(DriftLogTest, LoadReadsBothFiles) {
  fake::add(OLDER,
            "{\"v\":1,\"ev\":\"sync\",\"dev\":10,\"real\":5000,\"since_h\":2,\"drift_s\":120,"
            "\"drift_min_h\":1,\"fw\":\"x\"}\n");
  fake::add(CURRENT,
            "{\"v\":1,\"ev\":\"sleep\",\"dev\":20,\"bat\":62,\"fw\":\"x\"}\n"
            "{\"v\":1,\"ev\":\"wake\",\"dev\":30,\"bat_used\":2,\"bat_h\":0.5,\"fw\":\"x\"}\n");
  Summary summary;
  ASSERT_TRUE(load(summary));
  EXPECT_TRUE(summary.hasSync);
  EXPECT_EQ(summary.lastSync, 5000);
  EXPECT_TRUE(summary.hasDrift);
  EXPECT_EQ(summary.driftSeconds, 120);
  EXPECT_FLOAT_EQ(summary.driftPerHour, 1.0f);
  EXPECT_TRUE(summary.hasBatteryUsed);
  EXPECT_EQ(summary.batteryUsed, 2);
  EXPECT_FLOAT_EQ(summary.batteryPerHour, 0.5f);
}

TEST_F(DriftLogTest, LoadSkipsBadLines) {
  const std::string good = "{\"v\":1,\"ev\":\"sync\",\"dev\":10,\"real\":5000,\"fw\":\"x\"}\n";
  const std::string longSync =
      "{\"v\":1,\"ev\":\"sync\",\"dev\":11,\"real\":6000,\"fw\":\"" + std::string(MAX_LINE + 512, 'a') + "\"}\n";
  const std::string otherVersion = "{\"v\":2,\"ev\":\"sync\",\"dev\":12,\"real\":7000,\"fw\":\"x\"}\n";
  const std::string wakeLine = "{\"v\":1,\"ev\":\"wake\",\"dev\":13,\"bat_used\":3,\"bat_h\":1,\"fw\":\"x\"}\n";
  ASSERT_GT(longSync.size(), 512u);
  fake::add(CURRENT, good + longSync + otherVersion + wakeLine);
  Summary summary;
  ASSERT_TRUE(load(summary));
  EXPECT_EQ(summary.lastSync, 5000);
  EXPECT_TRUE(summary.hasBatteryUsed);  // the line after the overlong one is still read
  EXPECT_EQ(summary.batteryUsed, 3);
}

TEST_F(DriftLogTest, LoadLastLineWithoutNewline) {
  fake::add(CURRENT,
            "{\"v\":1,\"ev\":\"sync\",\"dev\":10,\"real\":5000,\"fw\":\"x\"}\n"
            "{\"v\":1,\"ev\":\"sync\",\"dev\":20,\"real\":9000,\"fw\":\"x\"}");
  Summary summary;
  ASSERT_TRUE(load(summary));
  EXPECT_EQ(summary.lastSync, 9000);
}

TEST_F(DriftLogTest, LoadLastWakeAndSyncReplaceEarlierOnes) {
  fake::add(CURRENT,
            "{\"v\":1,\"ev\":\"wake\",\"dev\":10,\"bat_used\":2,\"bat_h\":1,\"fw\":\"x\"}\n"
            "{\"v\":1,\"ev\":\"sync\",\"dev\":20,\"real\":5000,\"since_h\":1,\"drift_s\":60,"
            "\"drift_min_h\":1,\"fw\":\"x\"}\n"
            "{\"v\":1,\"ev\":\"wake\",\"dev\":30,\"fw\":\"x\"}\n"
            "{\"v\":1,\"ev\":\"sync\",\"dev\":40,\"real\":8000,\"fw\":\"x\"}\n");
  Summary summary;
  ASSERT_TRUE(load(summary));
  EXPECT_TRUE(summary.hasSync);
  EXPECT_EQ(summary.lastSync, 8000);
  EXPECT_FALSE(summary.hasDrift);
  EXPECT_FALSE(summary.hasBatteryUsed);
}

// The log file names must stay in DriftLog.cpp and its doc, so nothing else can reach the file.
TEST(DriftLogSources, FileNameOnlyInItsOwnSource) {
  namespace fs = std::filesystem;
  const fs::path root = REPO_ROOT_DIR;
  std::set<std::string> found;
  for (const char* dir : {"src", "lib"}) {
    for (const auto& item : fs::recursive_directory_iterator(root / dir)) {
      if (!item.is_regular_file()) continue;
      std::ifstream in(item.path(), std::ios::binary);
      const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      if (bytes.find("clock_drift") != std::string::npos)
        found.insert(fs::relative(item.path(), root).generic_string());
    }
  }
  EXPECT_EQ(found,
            (std::set<std::string>{"src/readingstats/power/DriftLog.cpp", "src/readingstats/power/drift-log.md"}));
}
