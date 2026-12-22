// The work behind the "Syncing device" page: when it starts, what its marker file says after a crash, and the clock
// sync with its 20 s limit. SplashRun, ClockSyncRun, WifiJoin, NetworkTime, TimeSource, TimeState, Dating and the held
// store are real; the radio, the clock, SNTP, the SD card, the battery and USB are fakes.
#include <Arduino.h>
#include <CrossPointSettings.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "Dating.h"
#include "SessionLogReader.h"
#include "WifiCredentialStore.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/power/SplashRule.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/SyncAge.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {
using clockSyncRun::Result;

constexpr unsigned long START = 100000;
constexpr int64_t FLOOR = 1760000000;  // the raw clock after a power-on with a restored floor
constexpr int64_t TRUE_TIME = 1780000000;
constexpr int64_t DELTA = TRUE_TIME - (FLOOR + 1000);  // the step: the raw clock reads FLOOR + 1000 before it
constexpr int64_t HOUR = 3600;
constexpr unsigned long NO_STEP = ~0UL;
constexpr unsigned long POLL = wifiJoin::POLL_MS;

unsigned long stepAt = NO_STEP;  // the SNTP task answers when the fake clock reaches this tick
void sntpTask(const unsigned long ticks) {
  if (stepAt != NO_STEP && ticks >= stepAt) {
    stepAt = NO_STEP;
    const int64_t before = fake::rawTime;
    timeSource::beginStep();
    fake::now = TRUE_TIME;
    fake::rawTime = TRUE_TIME;
    timeSource::recordStep(before, TRUE_TIME);
  }
}

// A stop that is requested once the clock reaches `at`.
struct StopAt {
  unsigned long at = ~0UL;
};
bool stopWhenDue(void* context) {
  const auto* stop = static_cast<const StopAt*>(context);
  return stop->at != ~0UL && fake_arduino::ticks >= stop->at;
}

heldSessions::Held make(const int64_t raw, const uint32_t span) {
  heldSessions::Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = 0;
  held.rawEnd = raw + 60;
  held.seconds = 60;
  held.pages = 5;
  held.startBp = 10;
  held.endBp = 20;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book");
  snprintf(held.path, sizeof(held.path), "/books/a.epub");
  return held;
}

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  if (!reader.open(0)) return out;
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session.start);
  std::sort(out.begin(), out.end());
  return out;
}

class SplashRunTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_wifi::reset();
    fake_store::saved.clear();
    fake_store::last.clear();
    fake_store::loads = 0;
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::keepsClock = true;
    fake::chipNow = 0;
    fake::now = FLOOR;
    fake::rawTime = FLOOR + 1000;
    fake_battery::known = true;
    fake_battery::percent = 50;
    fake_battery::reads = 0;
    fake_gpio::usb = false;
    timeSource::detail::pending = timeSource::PendingRecord{};
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    manualClock::detail::reset();
    dating::setPublished(nullptr);
    fake::chipPresent = false;
    SETTINGS = CrossPointSettings{};
    syncCredentials = SyncCredentials{};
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
  }

  static void saveAndSee(const std::string& ssid) {
    fake_store::saved.push_back({ssid, "pw-" + ssid});
    fake_wifi::inRange.push_back({ssid, -50});
  }
  static Result sync(const unsigned long startedAt = START, const wifiJoin::StopFn stop = nullptr,
                     void* context = nullptr) {
    return splashRun::sync(static_cast<uint32_t>(startedAt), stop, context);
  }
  static unsigned long spent() { return fake_arduino::ticks - START; }
  static bool radioOff() { return WiFi.getMode() == WIFI_MODE_NULL; }
  static bool markerExists() { return fake::files.count(splashRun::MARKER_PATH) != 0; }
  static void later(const int64_t seconds) { fake::rawTime += seconds; }
  static void holdOne() {
    ASSERT_EQ(heldSessions::append(make(FLOOR + 100, timeSource::snapshot().span)), heldSessions::Added::ADDED);
  }
  // A visit that tries and finds no network: the attempt counts.
  static void failedVisit() {
    saveAndSee("Far");
    fake_wifi::inRange.clear();
    ASSERT_TRUE(splashRun::start(true));
    EXPECT_EQ(sync(), Result::NO_NETWORK);
    splashRun::ended();
  }
};

}  // namespace

TEST_F(SplashRunTest, WithAutomaticSyncOffOrUnreadableNothingStartsOnAnyBoard) {
  saveAndSee("A");
  fake::add(KOReaderCredentialStore::getFilePath(), "{}");
  fake::resetCut();
  for (const bool readable : {true, false}) {
    for (const int board : {0, 1, 2}) {
      SCOPED_TRACE(std::to_string(readable) + " " + std::to_string(board));
      syncCredentials.syncOnSleep = !readable;  // what an unreadable file leaves in memory does not count
      syncCredentials.readable = readable;
      fake::keepsClock = board == 0;
      fake::chipPresent = board == 1;
      EXPECT_FALSE(splashRun::start(true));
    }
  }
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(fake_store::loads, 0);
  EXPECT_EQ(fake_battery::reads, 0);
  EXPECT_EQ(fake_wifi::touches, 0);
}

TEST_F(SplashRunTest, AnX4WithoutAKeptClockIsDueAtEveryWakeAndSavesNoTime) {
  saveAndSee("A");
  fake::keepsClock = false;
  for (const bool account : {true, false}) {
    syncCredentials.credentials = account;
    EXPECT_TRUE(splashRun::start(true));
    splashRun::ended();
    EXPECT_TRUE(splashRun::start(true));
    splashRun::ended();
  }
  EXPECT_EQ(fake::files.count(syncAge::PATH), 0u);
}

TEST_F(SplashRunTest, AChipBoardComparesWithTheChipTimeAlsoAfterAPowerCut) {
  saveAndSee("A");
  fake::keepsClock = false;
  fake::chipPresent = true;
  fake::chipNow = TRUE_TIME;
  SETTINGS.clockHasBeenSynced = 1;
  EXPECT_TRUE(splashRun::start(true)) << "never synced";
  splashRun::ended();

  timeSource::detail::rtc = timeSource::Record{};  // the power was cut in sleep
  timeSource::begin();
  later(HOUR * 100);  // the system clock does not count
  fake::chipNow = TRUE_TIME + 2 * HOUR + 59 * 60;
  EXPECT_FALSE(splashRun::start(true));
  fake::chipNow = TRUE_TIME + 3 * HOUR;
  syncCredentials.credentials = false;
  EXPECT_FALSE(splashRun::start(true)) << "no account and the time is set";
  syncCredentials.credentials = true;
  EXPECT_TRUE(splashRun::start(true));
  splashRun::ended();

  syncCredentials.credentials = false;
  fake::chipNow = 946684800;  // 2000-01-01: the chip lost its power
  EXPECT_TRUE(splashRun::start(true)) << "the chip needs its time";
}

TEST_F(SplashRunTest, ADamagedSyncTimeCountsAsNone) {
  failedVisit();
  const std::string good = fake::contents(syncAge::PATH);
  ASSERT_EQ(good.size(), 16u);
  EXPECT_LT(syncAge::seconds(), splashRule::INTERVAL_S);
  for (const std::string& bad : {std::string(), good.substr(0, 15), "\x02" + good.substr(1)}) {
    fake::add(syncAge::PATH, bad);
    EXPECT_EQ(syncAge::seconds(), sleepPolicy::NEVER);
  }
}

TEST_F(SplashRunTest, ASyncDatesTheHeldSessionsAndLeavesTheClockTrustedAndTheRadioOff) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 500;
  stepAt = START + 4000;
  holdOne();
  ASSERT_EQ(heldSessions::count(), 1u);
  ASSERT_NE(timeState::now().state, timeState::State::Trusted);

  ASSERT_TRUE(splashRun::start(true));
  EXPECT_TRUE(markerExists());
  EXPECT_EQ(sync(), Result::SYNCED);

  EXPECT_TRUE(radioOff());
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA}));
  auto log = std::make_unique<stepLog::Corrections>();
  ASSERT_TRUE(stepLog::load(*log));
  ASSERT_EQ(log->count, 1u);
  EXPECT_EQ(log->items[0].after, TRUE_TIME);
  EXPECT_EQ(timeState::now().state, timeState::State::Trusted);

  splashRun::ended();
  EXPECT_FALSE(markerExists());
  // The sync moved the clock by months. The three hours still count from the sync, not from before that step.
  EXPECT_FALSE(splashRun::start(true));
  later(HOUR * 3);
  ASSERT_EQ(timeState::now().state, timeState::State::Trusted);
  EXPECT_TRUE(splashRun::start(true)) << "whatever the clock state";
}

TEST_F(SplashRunTest, NoNetworkInRangeDatesNothingAndTriesAgainOnlyAfterThreeHours) {
  saveAndSee("A");
  fake_wifi::inRange.clear();
  holdOne();

  ASSERT_TRUE(splashRun::start(true));
  EXPECT_EQ(sync(), Result::NO_NETWORK);
  splashRun::ended();
  EXPECT_TRUE(radioOff());
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_EQ(fake::files.count(SessionLogReader::LOG_PATH), 0u);

  EXPECT_FALSE(splashRun::start(true));
  later(splashRule::INTERVAL_S - 1);
  EXPECT_FALSE(splashRun::start(true));
  later(1);
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, JoinedButNoTimeGivesUpAfterAboutFiveSeconds) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  ASSERT_TRUE(splashRun::start(true));
  EXPECT_EQ(sync(), Result::NO_TIME);
  EXPECT_TRUE(radioOff());
  EXPECT_GE(spent(), splashRun::TIME_WAIT_MS);
  EXPECT_LT(spent(), 1000 + 100 + 300 + splashRun::TIME_WAIT_MS + 300);
}

TEST_F(SplashRunTest, NetworksThatNeverAnswerEndAtTheLimitCountedFromThePageStart) {
  for (const unsigned long before : {0ul, 3000ul}) {
    SCOPED_TRACE(before);
    SetUp();
    saveAndSee("A");
    saveAndSee("B");
    const unsigned long startedAt = START - before;

    EXPECT_EQ(sync(startedAt), Result::TIME_LIMIT);
    EXPECT_TRUE(radioOff());
    EXPECT_GE(fake_arduino::ticks - startedAt, splashRun::LIMIT_MS);
    EXPECT_LE(fake_arduino::ticks - startedAt, splashRun::LIMIT_MS + POLL + 100);
  }
}

TEST_F(SplashRunTest, ALimitAlreadyPassedEndsWithoutTouchingTheRadio) {
  saveAndSee("A");
  holdOne();
  EXPECT_EQ(sync(START - splashRun::LIMIT_MS), Result::TIME_LIMIT);
  EXPECT_EQ(fake_wifi::touches, 0);
  EXPECT_TRUE(fake_wifi::calls.empty());
  EXPECT_EQ(fake_arduino::ticks, START);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(SplashRunTest, APowerPressStopsWithinOnePollWithTheRadioOffAndTheSessionsStillHeld) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 300;
  holdOne();
  StopAt stop{START + 3000};

  EXPECT_EQ(sync(START, stopWhenDue, &stop), Result::STOPPED);
  EXPECT_GE(spent(), 3000u);
  EXPECT_LT(spent(), 3000 + 150);
  EXPECT_TRUE(radioOff());
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_EQ(fake::files.count(SessionLogReader::LOG_PATH), 0u);
}

TEST_F(SplashRunTest, APowerCutMeansTheNextVisitTriesAtOnce) {
  failedVisit();
  EXPECT_FALSE(splashRun::start(true));

  timeSource::detail::rtc = timeSource::Record{};  // the RTC memory went
  timeSource::begin();
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, ALostClockTriesAgain) {
  failedVisit();
  EXPECT_FALSE(splashRun::start(true));
  timeSource::begin(/*clockLost=*/true);
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, AClockSetBackCountsAsNoAttempt) {
  failedVisit();
  later(-HOUR);
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, ACrashLeavesTheMarkerOnceAndTheAttemptStillBlocksForThreeHours) {
  saveAndSee("A");
  ASSERT_TRUE(splashRun::start(true));  // no ended(): the device crashed or lost power

  EXPECT_TRUE(splashRun::takeMarker());
  EXPECT_FALSE(markerExists());
  EXPECT_FALSE(splashRun::takeMarker());
  EXPECT_FALSE(splashRun::start(true));
  later(splashRule::INTERVAL_S);
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, AnEndedSplashLeavesNoMarker) {
  saveAndSee("A");
  ASSERT_TRUE(splashRun::start(true));
  splashRun::ended();
  EXPECT_FALSE(splashRun::takeMarker());
  splashRun::ended();  // twice is fine
}

TEST_F(SplashRunTest, AMarkerThatCannotBeWrittenMeansNoSplashAndNoAttempt) {
  saveAndSee("A");
  for (const int cutAfter : {0, 1}) {  // the file cannot be created, then the byte cannot be written
    SCOPED_TRACE(cutAfter);
    fake::resetCut();
    fake::cutAfter = cutAfter;
    EXPECT_FALSE(splashRun::start(true));
    EXPECT_EQ(fake::files.count(syncAge::PATH), 0u);
  }
  fake::resetCut();
  fake::files.erase(splashRun::MARKER_PATH);
  EXPECT_TRUE(splashRun::start(true)) << "no attempt was noted";
}

TEST_F(SplashRunTest, AHandSetClockUsesTheSameThreeHours) {
  saveAndSee("A");
  ASSERT_EQ(manualClock::set(TRUE_TIME - 1000), manualClock::Set::SET);
  ASSERT_EQ(timeState::now().state, timeState::State::Estimated);

  ASSERT_TRUE(splashRun::start(true));
  splashRun::ended();
  EXPECT_FALSE(splashRun::start(true));
  later(splashRule::INTERVAL_S - 1);
  EXPECT_FALSE(splashRun::start(true));
  later(1);
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, AWakeThatIsNotDueReadsNoNetworksAndNoBattery) {
  saveAndSee("A");
  EXPECT_FALSE(splashRun::start(false)) << "not a user wake";
  EXPECT_FALSE(markerExists());
  syncAge::restart();
  EXPECT_FALSE(splashRun::start(true)) << "just synced";
  EXPECT_FALSE(markerExists());
  EXPECT_EQ(fake_store::loads, 0);
  EXPECT_EQ(fake_battery::reads, 0);
}

TEST_F(SplashRunTest, NoSavedNetworkOrALowBatteryStartsNothingUnlessUsbPowers) {
  EXPECT_FALSE(splashRun::start(true)) << "nothing saved";
  EXPECT_GT(fake_store::loads, 0);
  fake_gpio::usb = true;
  EXPECT_FALSE(splashRun::start(true)) << "nothing saved, even on USB";
  fake_gpio::usb = false;

  saveAndSee("A");
  fake_battery::percent = 4;
  EXPECT_FALSE(splashRun::start(true));
  EXPECT_FALSE(markerExists());
  fake_gpio::usb = true;
  EXPECT_TRUE(splashRun::start(true));
}

TEST_F(SplashRunTest, AFailedSilentSyncDoesNotCountAsASplashAttempt) {
  saveAndSee("A");
  silentSync::detail::rtc = silentSync::Record{};
  silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false);
  silentSync::started(timeState::rawTime());
  silentSync::ended();
  EXPECT_FALSE(silentSync::due(silentSync::secondsSinceAttempt(timeSource::snapshot(), timeState::rawTime())));
  EXPECT_TRUE(splashRun::start(true));
}
