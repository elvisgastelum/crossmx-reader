#include <Arduino.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "WifiCredentialStore.h"
#include "network/WifiJoin.h"

namespace {

using wifiJoin::Pick;
using wifiJoin::Result;
using Names = std::vector<std::string>;

constexpr unsigned long START = 100000;

// Clock bookkeeping, filled by the delay hook: the longest single delay() of a run.
unsigned long previousTick = 0;
unsigned long longestDelay = 0;
void onDelay(const unsigned long ticks) {
  longestDelay = std::max(longestDelay, ticks - previousTick);
  previousTick = ticks;
}

// A stop that is requested once the clock reaches `at`.
struct StopAt {
  unsigned long at = ~0UL;
  int polls = 0;
};
bool stopWhenDue(void* context) {
  auto* stop = static_cast<StopAt*>(context);
  ++stop->polls;
  return fake_arduino::ticks - START >= stop->at - START && stop->at != ~0UL;
}

class WifiJoinTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_wifi::reset();
    fake_store::saved.clear();
    fake_store::last.clear();
    fake_store::loads = 0;
    fake_arduino::ticks = START;
    previousTick = START;
    longestDelay = 0;
    fake_arduino::onDelay = onDelay;
    fake_sntp::enabled = false;
    fake_sntp::restarts = 0;
    fake::startSyncCalls = 0;
    fake_sntp::onRestart = nullptr;
  }
  void TearDown() override { fake_arduino::onDelay = nullptr; }

  static void save(const std::string& ssid) { fake_store::saved.push_back({ssid, "pw-" + ssid}); }
  static void appears(const std::string& ssid, const int32_t rssi) { fake_wifi::inRange.push_back({ssid, rssi}); }

  static Result stats(const uint32_t limitMs = 0, const wifiJoin::StopFn stop = nullptr, void* context = nullptr) {
    return wifiJoin::join(
        {.pick = Pick::LAST_THEN_OTHER, .logTag = "T", .limitMs = limitMs, .stop = stop, .stopContext = context});
  }
  static Result sleep(const uint32_t limitMs = 0, const wifiJoin::StopFn stop = nullptr, void* context = nullptr) {
    return wifiJoin::join(
        {.pick = Pick::SCAN_IF_SEVERAL, .logTag = "T", .limitMs = limitMs, .stop = stop, .stopContext = context});
  }
};

}  // namespace

TEST_F(WifiJoinTest, StatsTriesTheLastNetworkThenTheFirstOtherOneWithoutAScan) {
  save("A");
  save("B");
  save("C");
  fake_store::last = "B";
  fake_wifi::joinAfter["A"] = 500;

  EXPECT_EQ(stats(), Result::JOINED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"B", "A"}));
  EXPECT_EQ(fake_wifi::scanStarts, 0);
}

TEST_F(WifiJoinTest, StatsTriesALastNetworkThatIsAlsoTheFirstSavedOneOnlyOnce) {
  save("A");
  save("B");
  save("C");
  fake_store::last = "A";

  EXPECT_EQ(stats(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
}

TEST_F(WifiJoinTest, StatsWithoutALastNetworkTriesTheFirstTwoSaved) {
  save("A");
  save("B");
  save("C");

  EXPECT_EQ(stats(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
  EXPECT_EQ(fake_wifi::scanStarts, 0);
}

TEST_F(WifiJoinTest, StatsIgnoresALastNetworkThatIsNoLongerSaved) {
  save("A");
  save("B");
  fake_store::last = "Gone";

  EXPECT_EQ(stats(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
}

TEST_F(WifiJoinTest, SleepWithOneSavedNetworkJoinsItWithoutAScan) {
  save("A");
  fake_wifi::joinAfter["A"] = 300;

  EXPECT_EQ(sleep(), Result::JOINED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A"}));
  EXPECT_EQ(fake_wifi::scanStarts, 0);
}

TEST_F(WifiJoinTest, SleepTriesTheOnlySavedNetworkOnceWhenItWasAlsoTheLastUsed) {
  save("A");
  fake_store::last = "A";

  EXPECT_EQ(sleep(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A"}));
}

TEST_F(WifiJoinTest, SleepWithSeveralScansAndTriesTheLastUsedFirstThenTheStrongest) {
  for (const char* ssid : {"A", "B", "C", "D"}) save(ssid);
  fake_store::last = "C";
  appears("A", -50);
  appears("B", -40);
  appears("C", -80);  // weakest, but the last one used
  appears("D", -30);

  EXPECT_EQ(sleep(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"C", "D"}));
  EXPECT_EQ(fake_wifi::scanStarts, 1);
}

TEST_F(WifiJoinTest, SleepKeepsTheStrongestEntryOfANetworkListedOncePerAccessPoint) {
  for (const char* ssid : {"A", "B", "C"}) save(ssid);
  appears("A", -80);
  appears("B", -60);
  appears("A", -40);
  appears("C", -70);

  EXPECT_EQ(sleep(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
}

TEST_F(WifiJoinTest, SleepTriesAtMostTwoAndOnlyNetworksInRange) {
  for (const char* ssid : {"A", "B", "C", "Away"}) save(ssid);
  appears("Stranger", -10);  // in range but not saved
  appears("A", -70);
  appears("B", -50);
  appears("C", -60);

  EXPECT_EQ(sleep(), Result::FAILED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"B", "C"}));
}

TEST_F(WifiJoinTest, SleepWithASavedNetworkOutOfRangeDoesNotTryIt) {
  save("A");
  save("Away");
  appears("A", -60);
  fake_wifi::joinAfter["A"] = 200;

  EXPECT_EQ(sleep(), Result::JOINED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A"}));
}

TEST_F(WifiJoinTest, AScanThatFindsNoSavedNetworkEndsWithNoNetworkAndNoJoin) {
  save("A");
  save("B");
  appears("Stranger", -30);

  EXPECT_EQ(sleep(), Result::NO_NETWORK);
  EXPECT_TRUE(fake_wifi::begins().empty());
  EXPECT_EQ(fake_wifi::scanDeletes, 1);
}

TEST_F(WifiJoinTest, AScanThatFailsEndsWithNoNetworkAndNoJoin) {
  save("A");
  save("B");
  appears("A", -30);
  fake_wifi::scanFails = true;

  EXPECT_EQ(sleep(), Result::NO_NETWORK);
  EXPECT_TRUE(fake_wifi::begins().empty());
  EXPECT_EQ(fake_wifi::scanDeletes, 1);
}

TEST_F(WifiJoinTest, AScanThatCannotStartEndsWithNoNetworkAndNoJoin) {
  save("A");
  save("B");
  appears("A", -30);
  fake_wifi::scanRefused = true;

  EXPECT_EQ(sleep(), Result::NO_NETWORK);
  EXPECT_TRUE(fake_wifi::begins().empty());
  EXPECT_EQ(fake_wifi::scanDeletes, 1);
}

TEST_F(WifiJoinTest, NoSavedNetworkLeavesTheRadioUntouched) {
  for (const Pick pick : {Pick::LAST_THEN_OTHER, Pick::SCAN_IF_SEVERAL, Pick::SCAN_ALWAYS}) {
    EXPECT_EQ(wifiJoin::join({.pick = pick, .logTag = "T"}), Result::NO_NETWORK);
  }
  EXPECT_EQ(fake_wifi::touches, 0);
  EXPECT_EQ(fake_store::loads, 3);
  EXPECT_EQ(fake_arduino::ticks, START);
}

TEST_F(WifiJoinTest, EachNetworkGetsTenSecondsThenTheJoinFails) {
  save("A");
  save("B");

  EXPECT_EQ(stats(), Result::FAILED);
  ASSERT_EQ(fake_wifi::beginTicks.size(), 2u);
  const unsigned long gap = fake_wifi::beginTicks[1] - fake_wifi::beginTicks[0];
  EXPECT_GE(gap, wifiJoin::NETWORK_TIMEOUT_MS);
  EXPECT_LT(gap, wifiJoin::NETWORK_TIMEOUT_MS + 300);
  EXPECT_GE(fake_arduino::ticks - START, 2 * wifiJoin::NETWORK_TIMEOUT_MS);
  EXPECT_LT(fake_arduino::ticks - START, 2 * wifiJoin::NETWORK_TIMEOUT_MS + 500);
}

TEST_F(WifiJoinTest, TheSecondNetworkJoinsAfterTheFirstTimesOut) {
  save("A");
  save("B");
  fake_wifi::joinAfter["B"] = 3000;

  EXPECT_EQ(stats(), Result::JOINED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
  EXPECT_GE(fake_arduino::ticks - START, wifiJoin::NETWORK_TIMEOUT_MS + 3000);
}

TEST_F(WifiJoinTest, TheStationIsPreparedAndCleanedBeforeEveryJoin) {
  save("A");
  save("B");

  EXPECT_EQ(stats(), Result::FAILED);
  EXPECT_EQ(fake_wifi::calls, (Names{"mode", "persistent:0", "scanMethod:all", "sortMethod:signal", "disconnect:1:1",
                                     "begin:A:pw-A", "disconnect:1:1", "begin:B:pw-B"}));
}

TEST_F(WifiJoinTest, ScanAlwaysScansEvenWithOneSavedNetwork) {
  save("A");
  appears("A", -60);
  fake_wifi::joinAfter["A"] = 200;

  EXPECT_EQ(wifiJoin::join({.pick = Pick::SCAN_ALWAYS, .logTag = "T"}), Result::JOINED);
  EXPECT_EQ(fake_wifi::scanStarts, 1);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A"}));
}

TEST_F(WifiJoinTest, ScanAlwaysDoesNotTryTheOnlySavedNetworkWhenTheScanMissesIt) {
  save("A");
  appears("Stranger", -60);

  EXPECT_EQ(wifiJoin::join({.pick = Pick::SCAN_ALWAYS, .logTag = "T"}), Result::NO_NETWORK);
  EXPECT_TRUE(fake_wifi::begins().empty());
}

TEST_F(WifiJoinTest, TheScanIsStartedAsyncAndDeletedWhenDone) {
  save("A");
  save("B");
  appears("A", -60);
  fake_wifi::scanMs = 3000;

  EXPECT_EQ(sleep(), Result::FAILED);
  EXPECT_EQ(fake_wifi::calls[1], "scan:async");  // right after "mode"
  EXPECT_EQ(fake_wifi::scanDeletes, 1);
  EXPECT_GE(fake_arduino::ticks - START, 3000u);
}

TEST_F(WifiJoinTest, AStopDuringTheScanEndsItWithinOnePoll) {
  save("A");
  save("B");
  appears("A", -60);
  fake_wifi::scanMs = fake_wifi::NEVER;
  StopAt stop{START + 1500};

  EXPECT_EQ(sleep(0, stopWhenDue, &stop), Result::STOPPED);
  EXPECT_GE(fake_arduino::ticks, stop.at);
  EXPECT_LE(fake_arduino::ticks - stop.at, wifiJoin::POLL_MS);
  EXPECT_EQ(fake_wifi::scanDeletes, 1);
  EXPECT_TRUE(fake_wifi::begins().empty());
}

TEST_F(WifiJoinTest, AStopDuringTheJoinEndsItWithinOnePoll) {
  save("A");
  save("B");
  StopAt stop{START + 2000};

  EXPECT_EQ(stats(0, stopWhenDue, &stop), Result::STOPPED);
  EXPECT_GE(fake_arduino::ticks, stop.at);
  EXPECT_LE(fake_arduino::ticks - stop.at, wifiJoin::POLL_MS);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A"}));
}

TEST_F(WifiJoinTest, AStopBeforeTheCallStartsNoNetwork) {
  save("A");
  StopAt stop{START};

  EXPECT_EQ(stats(0, stopWhenDue, &stop), Result::STOPPED);
  EXPECT_TRUE(fake_wifi::begins().empty());
}

TEST_F(WifiJoinTest, AStopInThePauseAfterTheDisconnectStartsNoNetwork) {
  save("A");
  StopAt stop{START + 50};

  EXPECT_EQ(stats(0, stopWhenDue, &stop), Result::STOPPED);
  EXPECT_TRUE(fake_wifi::begins().empty());
}

TEST_F(WifiJoinTest, AStopBetweenTheTwoNetworksStartsNoSecondOne) {
  save("A");
  save("B");
  StopAt stop{START + wifiJoin::NETWORK_TIMEOUT_MS + 50};

  EXPECT_EQ(stats(0, stopWhenDue, &stop), Result::STOPPED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A"}));
}

TEST_F(WifiJoinTest, TheTimeLimitDuringTheScanEndsItWithinOnePoll) {
  save("A");
  save("B");
  appears("A", -60);
  fake_wifi::scanMs = fake_wifi::NEVER;

  EXPECT_EQ(sleep(3000), Result::TIME_LIMIT);
  EXPECT_GE(fake_arduino::ticks - START, 3000u);
  EXPECT_LE(fake_arduino::ticks - START, 3000u + wifiJoin::POLL_MS);
  EXPECT_EQ(fake_wifi::scanDeletes, 1);
  EXPECT_TRUE(fake_wifi::begins().empty());
}

TEST_F(WifiJoinTest, TheTimeLimitDuringTheJoinEndsItWithinOnePoll) {
  save("A");

  EXPECT_EQ(stats(4000), Result::TIME_LIMIT);
  EXPECT_GE(fake_arduino::ticks - START, 4000u);
  EXPECT_LE(fake_arduino::ticks - START, 4000u + wifiJoin::POLL_MS);
}

TEST_F(WifiJoinTest, TheTimeLimitSpansBothNetworks) {
  save("A");
  save("B");

  EXPECT_EQ(stats(15000), Result::TIME_LIMIT);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
  EXPECT_GE(fake_arduino::ticks - START, 15000u);
  EXPECT_LE(fake_arduino::ticks - START, 15000u + wifiJoin::POLL_MS);
}

TEST_F(WifiJoinTest, TheTimeLimitCountsTheScanToo) {
  save("A");
  save("B");
  appears("A", -60);
  appears("B", -50);
  fake_wifi::scanMs = 4000;

  EXPECT_EQ(sleep(6000), Result::TIME_LIMIT);  // 4 s of scan leave 2 s for a join that takes 10
  EXPECT_LE(fake_arduino::ticks - START, 6000u + wifiJoin::POLL_MS);
}

TEST_F(WifiJoinTest, ANetworkThatJoinsRightAtTheLimitIsStillJoined) {
  save("A");
  fake_wifi::joinAfter["A"] = 1000;

  EXPECT_EQ(stats(1100), Result::JOINED);
}

TEST_F(WifiJoinTest, NoSingleDelayIsLongerThanOnePoll) {
  save("A");
  save("B");
  appears("A", -60);
  appears("B", -50);
  fake_wifi::scanMs = 5000;

  EXPECT_EQ(sleep(), Result::FAILED);
  EXPECT_GT(longestDelay, 0u);
  EXPECT_LE(longestDelay, wifiJoin::POLL_MS);
}

TEST_F(WifiJoinTest, TheTimesHoldAcrossAMillisWraparound) {
  save("A");
  save("B");
  fake_arduino::ticks = ~0UL - 3000;
  previousTick = fake_arduino::ticks;
  const unsigned long began = fake_arduino::ticks;
  fake_wifi::joinAfter["B"] = 2000;

  EXPECT_EQ(stats(), Result::JOINED);
  EXPECT_EQ(fake_wifi::begins(), (Names{"A", "B"}));
  EXPECT_GE(fake_arduino::ticks - began, wifiJoin::NETWORK_TIMEOUT_MS + 2000);
}

TEST_F(WifiJoinTest, TheLimitHoldsAcrossAMillisWraparound) {
  save("A");
  fake_arduino::ticks = ~0UL - 2000;
  previousTick = fake_arduino::ticks;
  const unsigned long began = fake_arduino::ticks;

  EXPECT_EQ(stats(5000), Result::TIME_LIMIT);
  EXPECT_GE(fake_arduino::ticks - began, 5000u);
  EXPECT_LE(fake_arduino::ticks - began, 5000u + wifiJoin::POLL_MS);
}

TEST_F(WifiJoinTest, JoiningRestartsSntpThatAlreadyRunningExactlyOnce) {
  save("A");
  fake_wifi::joinAfter["A"] = 500;
  fake_sntp::enabled = true;

  EXPECT_EQ(stats(), Result::JOINED);
  EXPECT_EQ(fake_sntp::restarts, 1);
  EXPECT_EQ(fake::startSyncCalls, 0);
}

TEST_F(WifiJoinTest, JoiningStartsSntpThatIsOff) {
  save("A");
  fake_wifi::joinAfter["A"] = 500;

  EXPECT_EQ(stats(), Result::JOINED);
  EXPECT_EQ(fake::startSyncCalls, 1);
  EXPECT_EQ(fake_sntp::restarts, 0);
}

TEST_F(WifiJoinTest, AFailedJoinNeverAsksForTheTime) {
  save("A");
  fake_sntp::enabled = true;

  EXPECT_EQ(stats(), Result::FAILED);
  EXPECT_EQ(fake_sntp::restarts, 0);
  EXPECT_EQ(fake::startSyncCalls, 0);
}

TEST_F(WifiJoinTest, AStoppedOrLimitedJoinNeverAsksForTheTime) {
  save("A");
  fake_sntp::enabled = true;

  EXPECT_EQ(stats(2000), Result::TIME_LIMIT);
  EXPECT_EQ(fake_sntp::restarts, 0);
  EXPECT_EQ(fake::startSyncCalls, 0);
}

TEST(WifiJoinBattery, AnUnknownLevelAllowsTheJoin) { EXPECT_TRUE(wifiJoin::sleepBatteryAllows(false, 0)); }

TEST(WifiJoinBattery, AKnownLevelBelowTwentyPercentDoesNot) {
  EXPECT_FALSE(wifiJoin::sleepBatteryAllows(true, 19));
  EXPECT_FALSE(wifiJoin::sleepBatteryAllows(true, 0));
}

TEST(WifiJoinBattery, TwentyPercentAllowsTheJoin) {
  EXPECT_TRUE(wifiJoin::sleepBatteryAllows(true, 20));
  EXPECT_TRUE(wifiJoin::sleepBatteryAllows(true, 100));
}
