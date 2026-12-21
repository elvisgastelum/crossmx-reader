// Which lines the clock log gets, when they are written, and what a restart or a power loss leaves.
#include <Arduino.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <WiFi.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

#include "readingstats/power/ClockLog.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"

namespace {
using driftLog::Entry;
using driftLog::Event;

constexpr char PATH[] = "/.crosspoint/clock_drift.jsonl";

std::vector<Entry> lines() {
  std::vector<Entry> out;
  if (!Storage.exists(PATH)) return out;
  HalFile file = Storage.open(PATH);
  std::string text(file.size(), '\0');
  EXPECT_EQ(file.read(text.data(), text.size()), static_cast<int>(text.size()));
  for (size_t at = 0; at < text.size();) {
    const size_t end = text.find('\n', at);
    Entry entry;
    EXPECT_TRUE(driftLog::parse(text.data() + at, end - at, entry));
    out.push_back(entry);
    at = end + 1;
  }
  return out;
}

std::string events() {
  std::string out;
  for (const Entry& entry : lines()) out += entry.event == Event::Sleep ? 'S' : entry.event == Event::Wake ? 'W' : 'N';
  return out;
}

void sleepAt(const uint8_t percent, const bool bluetoothOff = true) {
  driftLog::Reading reading;
  reading.batteryKnown = true;
  reading.percent = percent;
  reading.millivolts = 3850;
  clockLog::sleep(reading, bluetoothOff);
}

void powerOn() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
}

class ClockLogTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::keepsClock = true;
    fake::reset();
    fake::resetCut();
    fake::wifiMode = WIFI_MODE_NULL;
    powerManager.level = 50;
    powerOn();
  }
};
}  // namespace

TEST_F(ClockLogTest, ANormalWakeIsWrittenWithTheNextSleep) {
  clockLog::wake();  // the first start had no sleep before it
  sleepAt(60);
  EXPECT_EQ(events(), "S");

  powerManager.level = 58;
  const int before = fake::mutations;
  clockLog::wake();
  EXPECT_EQ(fake::mutations, before) << "a wake must not write";
  EXPECT_EQ(events(), "S");

  sleepAt(55);
  EXPECT_EQ(events(), "SWS");
  const auto log = lines();
  EXPECT_EQ(log[1].batteryUsed, 2);
  EXPECT_EQ(log[1].reading.millivolts, 3800);
  EXPECT_EQ(log[2].reading.percent, 55);
  EXPECT_EQ(log[2].reading.slowClockCal, 3600000u);
  EXPECT_NEAR(static_cast<double>(log[2].reading.deviceTime), static_cast<double>(time(nullptr)), 5);
}

TEST_F(ClockLogTest, ATimerWakeGetsItsWakeLineFromTheNextSleep) {
  sleepAt(60);
  sleepAt(59);
  EXPECT_EQ(events(), "SWS");
  EXPECT_EQ(lines()[1].batteryUsed, 1);
}

TEST_F(ClockLogTest, EverySyncGetsOneLineAlsoAfterASave) {
  const int64_t now = time(nullptr);
  timeSource::recordStep(100, now - 7200);
  ASSERT_TRUE(stepLog::save());  // dating moved it to the file
  timeSource::recordStep(now - 3660, now - 3600);
  timeSource::begin();  // a silent restart: RTC memory stays
  clockLog::wake();
  sleepAt(50);

  EXPECT_EQ(events(), "NNS");
  auto log = lines();
  EXPECT_FALSE(log[0].hasDrift);
  EXPECT_EQ(log[0].realTime, now - 7200);
  EXPECT_TRUE(log[1].hasDrift);
  EXPECT_EQ(log[1].driftSeconds, 60);
  EXPECT_FALSE(log[1].reading.batteryKnown);

  clockLog::wake();
  sleepAt(50);
  EXPECT_EQ(events(), "NNSWS") << "a sync is logged once";
}

TEST_F(ClockLogTest, ASilentSyncAddsItsLineBetweenTheWakeAndTheSleep) {
  const int64_t now = time(nullptr);
  timeSource::recordStep(100, now - 10800);
  sleepAt(60);
  EXPECT_EQ(events(), "NS");

  clockLog::wake();  // before the radio
  timeSource::recordStep(now - 540, now);
  ASSERT_TRUE(stepLog::save());
  sleepAt(59);
  EXPECT_EQ(events(), "NSWNS");
  EXPECT_EQ(lines()[3].driftSeconds, 540);
}

TEST_F(ClockLogTest, ASyncWhoseFileCannotBeReadYetIsLoggedLater) {
  const int64_t now = time(nullptr);
  timeSource::recordStep(100, now);
  ASSERT_TRUE(stepLog::save());
  ASSERT_TRUE(Storage.rename(stepLog::PATH, "/away"));  // a card that did not mount reads as no file
  sleepAt(50);
  EXPECT_EQ(events(), "S");
  ASSERT_TRUE(Storage.rename("/away", stepLog::PATH));
  sleepAt(50);
  EXPECT_EQ(events(), "SWNS");
}

TEST_F(ClockLogTest, MoreLinesThanOneWriteHoldsAreAllKept) {
  const int64_t now = time(nullptr);
  for (int i = 0; i < 7; ++i) timeSource::recordStep(now + i, now + i);
  sleepAt(50);
  EXPECT_EQ(events(), "NNNNNNNS");
}

TEST_F(ClockLogTest, LinesWaitWhileARadioIsOn) {
  sleepAt(60, /*bluetoothOff=*/false);
  EXPECT_EQ(events(), "");
  clockLog::wake();
  fake::wifiMode = WIFI_MODE_STA;
  sleepAt(58);
  EXPECT_EQ(events(), "");
  fake::wifiMode = WIFI_MODE_NULL;
  clockLog::wake();
  // The four lines in memory fill the batch. With Bluetooth on they cannot be written, so the next two are lost.
  sleepAt(57, /*bluetoothOff=*/false);
  EXPECT_EQ(events(), "");
  clockLog::wake();
  sleepAt(56);
  EXPECT_EQ(events(), "SWSWS");
}

// A start without a readable SD card ends before timeSource::begin(), so RTC memory still holds power-on garbage.
TEST_F(ClockLogTest, GarbageInRtcMemoryDoesNotHoldUpTheSleep) {
  timeSource::detail::rtc.magic = 0x5A5A5A5A;
  timeSource::detail::rtc.span = 0xDEADBEEF;
  timeSource::detail::rtc.generation = 0xFFFFFFF0;
  const std::clock_t start = std::clock();
  sleepAt(50);
  EXPECT_LT(static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC, 1.0);
  EXPECT_EQ(events(), "S");
}

TEST_F(ClockLogTest, APowerLossStartsOver) {
  timeSource::recordStep(100, time(nullptr) - 60);
  sleepAt(20);
  powerOn();
  clockLog::wake();
  sleepAt(90);
  EXPECT_EQ(events(), "NSS") << "no wake line: the cut ended that sleep";
  EXPECT_TRUE(std::isnan(lines()[2].hoursSinceSync));
}

TEST_F(ClockLogTest, SummaryShowsASyncMadeSinceTheLastSleepBeforeAnyWrite) {
  const int64_t now = time(nullptr);
  timeSource::recordStep(now - 3660, now - 3600);
  const int before = fake::mutations;
  driftLog::Summary summary;
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_TRUE(summary.hasSync);
  EXPECT_EQ(summary.lastSync, now - 3600);
  EXPECT_EQ(fake::mutations, before);
  EXPECT_EQ(events(), "");
}

TEST_F(ClockLogTest, SummaryShowsTheWakeJustNoted) {
  sleepAt(60);
  powerManager.level = 58;
  clockLog::wake();
  driftLog::Summary summary;
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_TRUE(summary.hasBatteryUsed);
  EXPECT_EQ(summary.batteryUsed, 2);
  EXPECT_EQ(events(), "S") << "the wake is not written yet";
}

TEST_F(ClockLogTest, SummaryShowsTheLastSleepOnly) {
  sleepAt(60);
  powerManager.level = 58;
  clockLog::wake();
  sleepAt(55);
  ASSERT_EQ(events(), "SWS");
  powerManager.level = 54;
  clockLog::wake();
  driftLog::Summary summary;
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_TRUE(summary.hasBatteryUsed);
  EXPECT_EQ(summary.batteryUsed, 1);
}

TEST_F(ClockLogTest, SummaryHasNoBatteryAfterACut) {
  sleepAt(60);
  sleepAt(20);
  powerOn();
  clockLog::wake();
  driftLog::Summary summary;
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_FALSE(summary.hasBatteryUsed) << "the value of an earlier sleep";
}

TEST_F(ClockLogTest, ASyncWithTheSettingOffIsTheLastSyncAndStartsTheNextDrift) {
  const int64_t now = time(nullptr);
  timeSource::recordStep(100, now - 6 * 3600);
  sleepAt(60);
  fake::keepsClock = false;
  timeSource::recordStep(now - 7300, now - 7200);
  fake::keepsClock = true;
  driftLog::Summary summary;
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_EQ(summary.lastSync, now - 7200);
  EXPECT_FALSE(summary.hasDrift);
  clockLog::wake();
  sleepAt(59);
  EXPECT_EQ(events(), "NSWS");
  EXPECT_NEAR(lines()[3].hoursSinceSync, 2.0f, 0.01f);

  timeSource::recordStep(now - 3600, now - 3540);
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_EQ(summary.driftSeconds, 60);
  EXPECT_FLOAT_EQ(summary.driftPerHour, 1.0f);
}

TEST_F(ClockLogTest, AskingForTheSummaryChangesNothingThatIsWrittenLater) {
  auto run = [](const bool ask) {
    fake::reset();
    fake::resetCut();
    powerManager.level = 50;
    powerOn();
    const int64_t now = time(nullptr);
    sleepAt(60);
    timeSource::recordStep(now - 3660, now - 3600);
    powerManager.level = 58;
    clockLog::wake();
    driftLog::Summary summary;
    if (ask) {
      const int before = fake::mutations;
      EXPECT_TRUE(clockLog::summary(summary));
      EXPECT_TRUE(clockLog::summary(summary));
      EXPECT_EQ(fake::mutations, before);
    }
    sleepAt(55);
    return lines();
  };
  const auto plain = run(false);
  const auto asked = run(true);
  ASSERT_EQ(plain.size(), asked.size());
  for (size_t i = 0; i < plain.size(); ++i) {
    EXPECT_EQ(plain[i].event, asked[i].event);
    EXPECT_EQ(plain[i].realTime, asked[i].realTime);
    EXPECT_EQ(plain[i].batteryUsed, asked[i].batteryUsed);
    EXPECT_EQ(plain[i].hasDrift, asked[i].hasDrift);
  }
}

TEST_F(ClockLogTest, NoLogGivesAnEmptySummaryAndTrue) {
  driftLog::Summary summary;
  summary.hasSync = true;
  ASSERT_TRUE(clockLog::summary(summary));
  EXPECT_FALSE(summary.hasSync);
  EXPECT_FALSE(summary.hasBatteryUsed);
}
