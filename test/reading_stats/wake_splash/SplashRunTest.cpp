// The start of the "Syncing device" page: when it is due, what its marker file says after a crash, and what counts as
// an attempt. Its sync is in SplashSyncTest.cpp. SplashRun, SyncAge, TimeSource and TimeState are real; the clock, the
// SD card, the battery and USB are fakes.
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

#include <string>

#include "Dating.h"
#include "WifiCredentialStore.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/power/SplashRule.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/SyncAge.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {
constexpr unsigned long START = 100000;
constexpr int64_t FLOOR = 1760000000;  // the raw clock after a power-on with a restored floor
constexpr int64_t TRUE_TIME = 1780000000;
constexpr int64_t HOUR = 3600;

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
    fake_sntp::enabled = true;
    fake_sntp::restarts = 0;
    fake_sntp::onRestart = nullptr;
    fake::startSyncCalls = 0;
  }
  void TearDown() override { fake::keepsClock = false; }

  static void saveAndSee(const std::string& ssid) {
    fake_store::saved.push_back({ssid, "pw-" + ssid});
    fake_wifi::inRange.push_back({ssid, -50});
  }
  static bool markerExists() { return fake::files.count(splashRun::MARKER_PATH) != 0; }
  static void later(const int64_t seconds) { fake::rawTime += seconds; }
  // A visit whose sync does nothing: the attempt counts.
  static void failedVisit() {
    saveAndSee("Far");
    ASSERT_TRUE(splashRun::start(true));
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
  for (int wake = 0; wake < 2; ++wake) {
    EXPECT_TRUE(splashRun::start(true)) << "the chip needs its time, and nothing can measure the three hours";
    splashRun::ended();
  }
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
