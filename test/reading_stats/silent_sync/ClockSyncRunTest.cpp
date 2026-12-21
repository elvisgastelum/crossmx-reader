// One clock correction over a saved network: what it asks of the radio, in which order the radio and the SD card
// are used, and what it leaves on the card. ClockSyncRun, WifiJoin, NetworkTime, TimeSource and StepLog are real.
#include <Arduino.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "WifiCredentialStore.h"
#include "readingstats/SessionLogReader.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/ClockSyncRun.h"
#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"

namespace {

using clockSyncRun::Result;

constexpr unsigned long START = 100000;
constexpr int64_t TRUE_TIME = 1780000000;
constexpr unsigned long NO_STEP = ~0UL;

unsigned long stepAt = NO_STEP;  // the SNTP task answers when the fake clock reaches this tick
void sntpTask(const unsigned long ticks) {
  if (stepAt != NO_STEP && ticks >= stepAt) {
    stepAt = NO_STEP;
    timeSource::recordStep(TRUE_TIME - 600, TRUE_TIME);
  }
}

// What the SD card had seen when each radio call was made.
std::vector<std::pair<std::string, int>> mutationsAtCall;
bool lateStep = false;  // an answer comes in right when the run stops the radio
void onRadioCall(const std::string& call) {
  mutationsAtCall.emplace_back(call, fake::mutations);
  if (lateStep && call == "disconnect:1:0") timeSource::recordStep(TRUE_TIME - 600, TRUE_TIME);
}

// A stop that is requested once the clock reaches `at`.
struct StopAt {
  unsigned long at = ~0UL;
  int polls = 0;
};
bool stopWhenDue(void* context) {
  auto* stop = static_cast<StopAt*>(context);
  ++stop->polls;
  return stop->at != ~0UL && fake_arduino::ticks >= stop->at;
}

class ClockSyncRunTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_wifi::reset();
    fake_wifi::onCall = onRadioCall;
    mutationsAtCall.clear();
    lateStep = false;
    fake_store::saved.clear();
    fake_store::last.clear();
    fake_store::loads = 0;
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::keepsClock = true;
    timeSource::detail::pending = timeSource::PendingRecord{};
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    fake_arduino::ticks = START;
    fake_arduino::onDelay = sntpTask;
    fake_sntp::enabled = true;
    fake_sntp::restarts = 0;
    fake_sntp::onRestart = nullptr;
    fake::startSyncCalls = 0;
    stepAt = NO_STEP;
  }
  void TearDown() override {
    fake::keepsClock = false;
    fake_arduino::onDelay = nullptr;
    fake_wifi::onCall = nullptr;
  }

  static void saveAndSee(const std::string& ssid) {
    fake_store::saved.push_back({ssid, "pw-" + ssid});
    fake_wifi::inRange.push_back({ssid, -50});
  }

  static Result run(const uint32_t limitMs = 0, const wifiJoin::StopFn stop = nullptr, void* context = nullptr,
                    const uint32_t timeWaitMs = networkTime::WAIT_MS) {
    return clockSyncRun::run(
        {.logTag = "T", .limitMs = limitMs, .timeWaitMs = timeWaitMs, .stop = stop, .stopContext = context});
  }

  static unsigned long spent() { return fake_arduino::ticks - START; }
  static bool radioOff() { return WiFi.getMode() == WIFI_MODE_NULL; }

  static std::unique_ptr<stepLog::Corrections> saved() {
    auto log = std::make_unique<stepLog::Corrections>();
    EXPECT_TRUE(stepLog::load(*log));
    return log;
  }
  static size_t queued() {
    timeSource::Correction items[timeSource::MAX_PENDING];
    return timeSource::pendingCorrections(items);
  }
  static bool fileSaved() { return fake::files.count(stepLog::PATH) != 0; }
};

}  // namespace

TEST_F(ClockSyncRunTest, ASyncSavesTheCorrectionOnceAfterTheRadioIsOffAndLeavesHeldSessionsHeld) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 500;
  stepAt = START + 4000;
  heldSessions::Held held;
  held.rawStart = 400;
  held.rawEnd = 460;
  held.seconds = 60;
  held.span = timeSource::snapshot().span;
  ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED);
  const std::string heldBefore = fake::contents(heldSessions::PATH);
  fake::resetCut();  // counts the card's writes from here

  EXPECT_EQ(run(), Result::SYNCED);

  ASSERT_TRUE(fileSaved());
  EXPECT_EQ(fake::contents(stepLog::PATH).size(), size_t{4 + 32 + 4});
  EXPECT_EQ(fake::replaces, 1);
  const auto log = saved();
  ASSERT_EQ(log->count, 1u);
  EXPECT_EQ(log->items[0].after, TRUE_TIME);
  EXPECT_EQ(queued(), 0u);

  EXPECT_TRUE(radioOff());
  ASSERT_FALSE(mutationsAtCall.empty());
  EXPECT_EQ(mutationsAtCall.back().first, "mode");
  EXPECT_EQ(mutationsAtCall.back().second, 0) << "the radio stops before the first write to the card";
  EXPECT_GT(fake::mutations, 0);

  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_EQ(fake::contents(heldSessions::PATH), heldBefore);
  EXPECT_EQ(fake::files.count(SessionLogReader::LOG_PATH), 0u) << "no session reaches the log";
}

TEST_F(ClockSyncRunTest, ItScansEvenWithOneSavedNetwork) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  stepAt = START + 3000;
  EXPECT_EQ(run(), Result::SYNCED);
  EXPECT_EQ(fake_wifi::scanStarts, 1);
  EXPECT_EQ(fake_wifi::begins(), (std::vector<std::string>{"A"}));
}

TEST_F(ClockSyncRunTest, ANetworkOutOfRangeIsNoNetworkAndTheRadioIsOff) {
  fake_store::saved.push_back({"A", "pw"});
  fake_wifi::inRange.push_back({"Other", -40});
  EXPECT_EQ(run(), Result::NO_NETWORK);
  EXPECT_TRUE(fake_wifi::begins().empty());
  EXPECT_TRUE(radioOff());
  EXPECT_GT(fake_wifi::touches, 0);
  EXPECT_FALSE(fileSaved());
}

TEST_F(ClockSyncRunTest, WithNothingSavedTheRadioIsNeverTouched) {
  EXPECT_EQ(run(), Result::NO_NETWORK);
  EXPECT_EQ(fake_wifi::touches, 0);
  EXPECT_TRUE(fake_wifi::calls.empty());
  EXPECT_TRUE(radioOff());
  EXPECT_FALSE(fileSaved());
}

TEST_F(ClockSyncRunTest, ANetworkThatRefusesTheJoinIsJoinFailed) {
  saveAndSee("A");
  EXPECT_EQ(run(), Result::JOIN_FAILED);
  EXPECT_TRUE(radioOff());
  EXPECT_GE(spent(), wifiJoin::NETWORK_TIMEOUT_MS);
  EXPECT_FALSE(fileSaved());
}

TEST_F(ClockSyncRunTest, JoinedButNoTimeIsNoTimeAfterTheWait) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  EXPECT_EQ(run(), Result::NO_TIME);
  EXPECT_TRUE(radioOff());
  EXPECT_GE(spent(), networkTime::WAIT_MS);
  EXPECT_LT(spent(), 1000 + 100 + 300 + networkTime::WAIT_MS + 300);
  EXPECT_FALSE(fileSaved());
}

TEST_F(ClockSyncRunTest, AShorterTimeWaitGivesNoTimeAfterThatWaitAndTheDefaultStaysTenSeconds) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  EXPECT_EQ(run(0, nullptr, nullptr, 5000), Result::NO_TIME);
  EXPECT_TRUE(radioOff());
  EXPECT_GE(spent(), 5000u);
  EXPECT_LT(spent(), 1000 + 100 + 300 + 5000 + 300);
}

TEST_F(ClockSyncRunTest, AnAnswerThatComesInAsTheWaitGivesUpIsNotLost) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  lateStep = true;
  EXPECT_EQ(run(), Result::NO_TIME);
  ASSERT_TRUE(fileSaved());
  const auto log = saved();
  ASSERT_EQ(log->count, 1u);
  EXPECT_EQ(queued(), 0u);
}

TEST_F(ClockSyncRunTest, AStopEndsTheRunWithinOnePollInTheScanTheJoinAndTheWait) {
  struct Case {
    const char* name;
    unsigned long scanMs;
    unsigned long joinMs;
    unsigned long stopAfter;
  };
  for (const Case& c : {Case{"scan", 5000, 300, 500}, Case{"join", 1000, 8000, 3000}, Case{"wait", 1000, 300, 4000}}) {
    SCOPED_TRACE(c.name);
    SetUp();
    saveAndSee("A");
    fake_wifi::scanMs = c.scanMs;
    fake_wifi::joinAfter["A"] = c.joinMs;
    StopAt stop{START + c.stopAfter};

    EXPECT_EQ(run(0, stopWhenDue, &stop), Result::STOPPED);
    EXPECT_GE(spent(), c.stopAfter);
    EXPECT_LT(spent(), c.stopAfter + 150);
    EXPECT_TRUE(radioOff());
    EXPECT_FALSE(fileSaved());
  }
}

TEST_F(ClockSyncRunTest, TheLimitEndsTheRunInTheScanTheJoinAndTheWait) {
  struct Case {
    const char* name;
    unsigned long scanMs;
    unsigned long joinMs;
    uint32_t limit;
  };
  const unsigned long never = fake_wifi::NEVER;
  for (const Case& c :
       {Case{"scan", never, 300, 1500}, Case{"join", 1000, never, 3000}, Case{"wait", 1000, 300, 5000}}) {
    SCOPED_TRACE(c.name);
    SetUp();
    saveAndSee("A");
    fake_wifi::scanMs = c.scanMs;
    if (c.joinMs != never) fake_wifi::joinAfter["A"] = c.joinMs;

    EXPECT_EQ(run(c.limit), Result::TIME_LIMIT);
    EXPECT_GE(spent(), c.limit);
    EXPECT_LE(spent(), c.limit + 200);
    EXPECT_TRUE(radioOff());
  }
}

TEST_F(ClockSyncRunTest, ALimitBeyondTheWaitStillEndsWithNoTime) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  EXPECT_EQ(run(25000), Result::NO_TIME);
  EXPECT_LT(spent(), 25000u);
}

TEST_F(ClockSyncRunTest, ALimitThatFitsTheWaitLetsAStepThrough) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  stepAt = START + 6000;
  EXPECT_EQ(run(7000), Result::SYNCED);
  EXPECT_LE(spent(), 7000u + 200);
}
