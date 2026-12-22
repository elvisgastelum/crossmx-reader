// Sleep and wake of the X4 with its clock kept running: which starts probe the panel, what a timer wake does, and
// the order of the pin calls. ClockSleep, SilentSync, SleepPolicy, HalGPIO and HalPowerManager are the real files.
#include <Arduino.h>
#include <BoardConfig.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <PowerManager.h>
#include <TrustedTime.h>
#include <WifiCredentialStore.h>
#include <XteinkDetect.h>
#include <esp_sleep.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "readingstats/power/ClockLog.h"
#include "readingstats/power/ClockSleep.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/power/WakeRoute.h"
#include "readingstats/sync/AutomaticSync.h"
#include "readingstats/sync/SilentWakeSync.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

// Stands in for the sleep: the device does not come back from it.
struct Asleep {};

namespace freeink {
bool PowerManager::armPowerButtonWakeup() { return fake_hw::op("arm"), true; }
void PowerManager::powerDownRailsForSleep() { fake_hw::op("rails"); }
void PowerManager::deepSleep() {
  fake_hw::op("sleep");
  throw Asleep{};
}
void PowerManager::deepSleepUntilPowerButton() {
  fake_hw::op("sleep after release");
  throw Asleep{};
}
}  // namespace freeink

// The clock log has its own test (clock_log/). Here: when it is asked.
void clockLog::sleep(const driftLog::Reading reading, const bool bluetoothOff) {
  fake_hw::op(bluetoothOff ? "log" : "log, bluetooth on", reading.percent);
  EXPECT_EQ(fake::noteCalls, 0) << "the write comes before the time is saved for the cut";
}

// ClockSleep.cpp only hands the renderer on to the sync.
class GfxRenderer {};

// The clock log wakes before a sync, and the sync and the Automatic Sync setting have their own tests (silent_sync/).
// Here: when they run, and what the wake had done by then.
namespace {
struct FakeRun {
  int calls = 0;
  int readsBefore = -1;   // battery readings when it was called
  int mountsBefore = -1;  // SD card mounts when it was called
  unsigned long spendMs = 0;
  bool pressAfterSpend = false;  // the power button goes down after spendMs
  bool stopped = false;
  std::optional<syncProcess::Report> report;
};
FakeRun syncRun;
bool automaticSyncOn = true;
timeSource::Snapshot clockNow;
int64_t rawNow = 1800000000;
}  // namespace

void clockLog::wake() { fake_hw::op("wake"); }
timeSource::Snapshot timeSource::snapshot() { return clockNow; }
int64_t timeState::rawTime() { return rawNow; }
bool automaticSync::allowsWifi(syncProcess::Trigger) { return automaticSyncOn; }
std::optional<syncProcess::Report> silentWakeSync::run(GfxRenderer&, const wifiJoin::StopFn stop,
                                                       void* const stopContext) {
  fake_hw::op("sync");
  ++syncRun.calls;
  syncRun.readsBefore = fake_adc::reads;
  syncRun.mountsBefore = fake::mounts;
  fake_hw::nowMs += syncRun.spendMs;
  if (syncRun.pressAfterSpend) fake_hw::powerPressed = true;
  if (stop) syncRun.stopped = stop(stopContext);
  return syncRun.report;
}

namespace {
using Ops = std::vector<std::string>;
using wakeRoute::Route;

constexpr uint32_t MV_20 = 1870;  // at the pin; the X4 halves the battery voltage
constexpr uint32_t MV_21 = 1872;
constexpr uint32_t MV_3 = 1760;
constexpr uint32_t MV_50 = 1910;
constexpr int SAMPLES = 5;  // ADC samples of one battery reading
constexpr int THREE_HOURS = 3 * 60 * 60;
constexpr int FOUR_HOURS = 4 * 60 * 60;

size_t indexOf(const Ops& ops, const std::string& op) { return std::find(ops.begin(), ops.end(), op) - ops.begin(); }
bool has(const std::string& op) { return indexOf(fake_hw::ops, op) < fake_hw::ops.size(); }

class WakeRouteTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::keepsClock = true;
    fake::noteCalls = 0;
    fake::mounts = 0;
    fake_hw::usb = false;
    fake_hw::powerPressed = false;
    fake_hw::powerReleasedAtMs = ~0UL;
    fake_hw::nowMs = 0;
    fake_hw::deviceOverride = 1;
    fake_hw::verdict = 0;
    fake_hw::resetReason = ESP_RST_POWERON;
    fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_UNDEFINED;
    gpio = HalGPIO();
    syncRun = FakeRun{};
    automaticSyncOn = true;
    clockNow = timeSource::Snapshot{};
    rawNow = 1800000000;
    fake_store::saved.clear();
    fake_store::loads = 0;
    silentSync::detail::rtc = silentSync::Record{};
    attemptedAgo(0);  // a sync is not due
    battery(MV_50);
    // Leaves no pin parked, no low battery remembered, no battery reading kept and no card waiting, whatever ran
    // before: the first plan() ends a silent wake that a test left open.
    gpio.begin();
    clockSleep::plan(/*bluetoothOff=*/true);
    battery(MV_50);
    clockSleep::plan(/*bluetoothOff=*/true);
    sleepOps({});
    fake::noteCalls = 0;
    fake::mounts = 0;
    fake_store::loads = 0;
    fake_hw::ops.clear();
  }

  static void battery(const uint32_t mv) { fake_adc::feed({mv}); }

  static void attemptedAgo(const int64_t seconds) {
    silentSync::started(rawNow - seconds);
    silentSync::ended();
  }
  static void savedNetwork() { fake_store::saved.push_back({"home", "pw"}); }

  static void deviceIs(const uint8_t deviceOverride, const freeink::XteinkVerdict verdict) {
    fake_hw::deviceOverride = deviceOverride;
    fake_hw::verdict = static_cast<int>(verdict);
    HalPowerManager::releaseParkedPins();  // as every normal start does
    gpio = HalGPIO();
    gpio.begin();
    fake_hw::ops.clear();
  }

  // What setup() does on a start with this reset reason, up to its decision. Sets `silent`; true: boots normally.
  static bool start(const int reset, const int cause) {
    fake_hw::resetReason = reset;
    fake_hw::wakeupCause = cause;
    fake_hw::ops.clear();
    gpio = HalGPIO();
    HalPowerManager::restoreLatch();
    BoardConfig::holdPowerRails();
    silent = silentSync::begin(gpio.isTimerWake(), gpio.isCrashRestart());
    if (!silent) HalPowerManager::releaseParkedPins();
    gpio.begin(wakeRoute::probesPanel(wakeRoute::route(silent, false)));
    GfxRenderer renderer;
    return silent ? clockSleep::timerWakeBoots(renderer) : true;
  }
  static inline bool silent = false;

  // What setup() does on a timer wake, up to its decision.
  static bool timerWake() { return start(ESP_RST_DEEPSLEEP, ESP_SLEEP_WAKEUP_TIMER); }

  static Ops sleepOps(const HalPowerManager::ClockSleep& clock, const bool wakeOnHeldButton = false) {
    fake_hw::ops.clear();
    HalPowerManager::prepareClockSleep(gpio, clock);
    EXPECT_THROW(powerManager.startDeepSleep(gpio, wakeOnHeldButton), Asleep);
    return fake_hw::ops;
  }
};

const Ops CUT_AS_TODAY = {"release 13", "output 13", "low 13", "hold 13", "rails", "sleep after release"};

void expectCut(const HalPowerManager::ClockSleep& clock) {
  EXPECT_FALSE(clock.keepClock);
  EXPECT_FALSE(clock.holdLatch);
  EXPECT_EQ(clock.timerSeconds, 0u);
}
}  // namespace

TEST(WakeRoute, OnlyATimerWakeWithoutAPressSkipsThePanelProbe) {
  struct Case {
    bool timerWake, powerPressed;
    Route route;
    bool probes;
  };
  for (const Case& c : {Case{false, false, Route::Boot, true}, Case{false, true, Route::Boot, true},
                        Case{true, false, Route::TimerCheck, false}, Case{true, true, Route::Boot, true}}) {
    EXPECT_EQ(wakeRoute::route(c.timerWake, c.powerPressed), c.route) << c.timerWake << c.powerPressed;
    EXPECT_EQ(wakeRoute::probesPanel(c.route), c.probes) << c.timerWake << c.powerPressed;
  }
}

TEST(WakeRoute, ASilentStartIsTheTimerOrTheRestartAfterACrashInTheSilentSync) {
  struct Case {
    bool timerWake, syncWasRunning, crashRestart, silent;
  };
  for (const Case& c : {Case{false, false, false, false}, Case{false, false, true, false},
                        Case{false, true, false, false}, Case{false, true, true, true}, Case{true, false, false, true},
                        Case{true, false, true, true}, Case{true, true, false, true}, Case{true, true, true, true}}) {
    EXPECT_EQ(wakeRoute::silentStart(c.timerWake, c.syncWasRunning, c.crashRestart), c.silent)
        << c.timerWake << c.syncWasRunning << c.crashRestart;
  }
}

TEST_F(WakeRouteTest, PolicyOffSleepsExactlyAsToday) {
  fake::keepsClock = false;
  fake_adc::feed({MV_20});
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  expectCut(clock);
  EXPECT_EQ(fake::noteCalls, 0);
  EXPECT_EQ(fake_adc::reads, 0);
  EXPECT_TRUE(fake_hw::ops.empty());
  EXPECT_EQ(sleepOps(clock), CUT_AS_TODAY);
  EXPECT_EQ(sleepOps(clock, true), (Ops{"release 13", "output 13", "low 13", "hold 13", "rails", "arm", "sleep"}));
}

TEST_F(WakeRouteTest, StartAfterACutIsTheStartOfToday) {
  HalPowerManager::restoreLatch();
  HalPowerManager::releaseParkedPins();
  EXPECT_TRUE(fake_hw::ops.empty());
  gpio.begin();
  EXPECT_EQ(fake_hw::ops, (Ops{"release 13", "output 13", "high 13", "probe", "spi"}));
}

TEST_F(WakeRouteTest, AboveTwentyPercentKeepsTheClockForThreeHours) {
  battery(MV_21);
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_TRUE(clock.keepClock);
  EXPECT_TRUE(clock.holdLatch);
  EXPECT_EQ(clock.timerSeconds, static_cast<uint32_t>(THREE_HOURS));
  EXPECT_EQ(fake::noteCalls, 0);
  EXPECT_EQ(fake_hw::ops, (Ops{"log 21"}));

  EXPECT_EQ(sleepOps(clock), (Ops{"high 13",     "output 13", "release 13",         "hold 13",  // latch
                                  "high 21",     "output 21", "release 21",         "hold 21",  // panel CS
                                  "low 4",       "output 4",  "release 4",          "hold 4",   // panel DC
                                  "high 12",     "output 12", "release 12",         "hold 12",  // SD CS
                                  "high 8",      "output 8",  "release 8",          "hold 8",   // SCLK
                                  "high 10",     "output 10", "release 10",         "hold 10",  // MOSI
                                  "high 5",      "output 5",  "release 5",                      // panel RESET
                                  "timer 10800", "rails",     "sleep after release"}));
}

TEST_F(WakeRouteTest, TwentyPercentSavesTheTimeAndCuts) {
  battery(MV_20);
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  expectCut(clock);
  EXPECT_EQ(fake::noteCalls, 1);
  EXPECT_EQ(sleepOps(clock), CUT_AS_TODAY);
}

TEST_F(WakeRouteTest, OneLowReadingAloneDoesNotCut) {
  fake_adc::feed({MV_20, MV_20, MV_20, MV_20, MV_20, MV_50});
  EXPECT_TRUE(clockSleep::plan(/*bluetoothOff=*/true).holdLatch);
  EXPECT_EQ(fake_adc::reads, 10);
}

TEST_F(WakeRouteTest, UnknownBatteryNeverCuts) {
  battery(0);
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_TRUE(clock.holdLatch);
  EXPECT_EQ(clock.timerSeconds, static_cast<uint32_t>(THREE_HOURS));
}

TEST_F(WakeRouteTest, LowBatteryOnUsbSavesTheTimeAndDropsTheLatch) {
  fake_hw::usb = true;
  battery(MV_20);
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_TRUE(clock.keepClock);
  EXPECT_FALSE(clock.holdLatch);
  EXPECT_EQ(fake::noteCalls, 1);

  const Ops ops = sleepOps(clock);
  EXPECT_EQ(Ops(ops.end() - CUT_AS_TODAY.size(), ops.end()), CUT_AS_TODAY);
  EXPECT_TRUE(has("hold 21"));
  EXPECT_TRUE(has("timer 10800"));

  // The low answer stays while the battery cannot be read.
  fake::noteCalls = 0;
  battery(0);
  EXPECT_FALSE(clockSleep::plan(/*bluetoothOff=*/true).holdLatch);
  // The wake does not drive GPIO13: no hold keeps it high.
  fake_hw::ops.clear();
  HalPowerManager::restoreLatch();
  EXPECT_TRUE(fake_hw::ops.empty());
}

TEST_F(WakeRouteTest, OnlyAConfirmedX4KeepsTheLatch) {
  using freeink::XteinkVerdict;
  struct Case {
    const char* name;
    uint8_t deviceOverride;
    XteinkVerdict verdict;
    bool keeps;
  };
  for (const Case& c : {Case{"X4 by probe", 0, XteinkVerdict::X4Confirmed, true},
                        Case{"X4 by override", 1, XteinkVerdict::Inconclusive, true},
                        Case{"unclear", 0, XteinkVerdict::Inconclusive, false},
                        Case{"X3 by probe", 0, XteinkVerdict::X3Confirmed, false},
                        Case{"X3 by override", 2, XteinkVerdict::Inconclusive, false}}) {
    SCOPED_TRACE(c.name);
    deviceIs(c.deviceOverride, c.verdict);
    EXPECT_EQ(gpio.isConfirmedX4(), c.keeps);
    battery(MV_50);
    EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).keepClock, c.keeps);
    // The HAL refuses too, whatever it is asked.
    const Ops ops = sleepOps({true, true, 60});
    if (!c.keeps) EXPECT_EQ(ops, CUT_AS_TODAY);
  }
}

TEST_F(WakeRouteTest, WakeDrivesTheLatchBeforeItReleasesTheHold) {
  sleepOps(clockSleep::plan(/*bluetoothOff=*/true));
  fake_hw::ops.clear();
  HalPowerManager::restoreLatch();
  EXPECT_EQ(fake_hw::ops, (Ops{"high 13", "output 13", "release 13"}));
}

TEST_F(WakeRouteTest, NormalWakeReleasesEveryParkedPinOnce) {
  sleepOps(clockSleep::plan(/*bluetoothOff=*/true));
  fake_hw::ops.clear();
  HalPowerManager::releaseParkedPins();
  for (const int pin : {21, 4, 12, 8, 10}) EXPECT_TRUE(has("release " + std::to_string(pin))) << pin;
  fake_hw::ops.clear();
  HalPowerManager::releaseParkedPins();
  EXPECT_TRUE(fake_hw::ops.empty());
}

TEST_F(WakeRouteTest, TimerWakeChecksTheBatteryAndSleepsAgain) {
  sleepOps(clockSleep::plan(/*bluetoothOff=*/true));
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(gpio.getWakeupReason(), HalGPIO::WakeupReason::Timer);
  // Only the latch was touched, and it never went low: no panel probe, no bus, the parked pins stay held.
  const Ops expected = {"high 13",    "output 13", "release 13",  // restoreLatch()
                        "release 13", "output 13", "high 13",     // holdPowerRails()
                        "release 13", "output 13", "high 13"};    // and again once the board is known
  EXPECT_EQ(fake_hw::ops, expected);

  // The clock log gets the SD card and its bus. The panel stays deselected.
  fake_hw::ops.clear();
  EXPECT_TRUE(clockSleep::plan(/*bluetoothOff=*/true).holdLatch);
  EXPECT_EQ(fake::mounts, 1);
  EXPECT_LT(indexOf(fake_hw::ops, "release 12"), indexOf(fake_hw::ops, "log 50"));
  EXPECT_FALSE(has("release 21"));
  EXPECT_FALSE(has("release 4"));

  battery(MV_20);
  const auto cut = clockSleep::plan(/*bluetoothOff=*/true);
  expectCut(cut);
  EXPECT_EQ(fake::noteCalls, 1);
  // A press or USB can keep the power on through this cut, so no pin may stay held for the next start.
  const Ops ops = sleepOps(cut);
  for (const int pin : {21, 4, 12, 8, 10}) {
    EXPECT_TRUE(has("release " + std::to_string(pin))) << pin;
    EXPECT_FALSE(has("hold " + std::to_string(pin))) << pin;
  }
  EXPECT_LT(indexOf(ops, "low 13"), indexOf(ops, "hold 13"));
  fake_hw::ops.clear();
  HalPowerManager::restoreLatch();
  HalPowerManager::releaseParkedPins();
  EXPECT_TRUE(fake_hw::ops.empty());
}

TEST_F(WakeRouteTest, PowerPressDuringATimerWakeBootsWithThePanel) {
  sleepOps(clockSleep::plan(/*bluetoothOff=*/true));
  fake_hw::powerPressed = true;
  EXPECT_TRUE(timerWake());
  EXPECT_EQ(gpio.getWakeupReason(), HalGPIO::WakeupReason::PowerButton);
  EXPECT_LT(indexOf(fake_hw::ops, "release 21"), indexOf(fake_hw::ops, "probe"));
  EXPECT_LT(indexOf(fake_hw::ops, "release 12"), indexOf(fake_hw::ops, "spi"));
  EXPECT_TRUE(has("spi"));
  // A silent wake may have mounted the SD card: its bus stops before the panel probe and the start of the bus.
  EXPECT_LT(indexOf(fake_hw::ops, "release 21"), indexOf(fake_hw::ops, "spi end"));
  EXPECT_LT(indexOf(fake_hw::ops, "spi end"), indexOf(fake_hw::ops, "probe"));
  EXPECT_LT(indexOf(fake_hw::ops, "probe"), indexOf(fake_hw::ops, "spi"));
}

// setup() offers the splash only to a start that goes on and whose reason is the power button
// (test/test_sleep_paths.py). A timer wake never is one: it sleeps again, unless power is pressed.
TEST_F(WakeRouteTest, ATimerWakeNeverRoutesToTheSplash) {
  const auto splashOffered = [](const bool boots) {
    return boots && gpio.getWakeupReason() == HalGPIO::WakeupReason::PowerButton;
  };
  for (const bool usb : {false, true}) {
    for (const uint32_t mv : {MV_20, MV_50}) {
      fake_hw::usb = usb;
      battery(mv);
      EXPECT_FALSE(splashOffered(timerWake())) << usb << mv;
      EXPECT_EQ(gpio.getWakeupReason(), HalGPIO::WakeupReason::Timer) << usb << mv;
    }
  }
  fake_hw::usb = false;
  battery(MV_50);
  EXPECT_TRUE(splashOffered(start(ESP_RST_DEEPSLEEP, ESP_SLEEP_WAKEUP_GPIO)));
  fake_hw::powerPressed = true;
  EXPECT_TRUE(splashOffered(timerWake()));
}

TEST_F(WakeRouteTest, OtherWakeReasonsStayTheSame) {
  struct Case {
    int reset, cause;
    bool usb;
    HalGPIO::WakeupReason reason;
  };
  using Reason = HalGPIO::WakeupReason;
  for (const Case& c : {Case{ESP_RST_DEEPSLEEP, ESP_SLEEP_WAKEUP_GPIO, false, Reason::PowerButton},
                        Case{ESP_RST_POWERON, ESP_SLEEP_WAKEUP_UNDEFINED, false, Reason::PowerButton},
                        Case{ESP_RST_POWERON, ESP_SLEEP_WAKEUP_UNDEFINED, true, Reason::AfterUSBPower},
                        Case{ESP_RST_UNKNOWN, ESP_SLEEP_WAKEUP_UNDEFINED, true, Reason::AfterFlash},
                        Case{ESP_RST_SW, ESP_SLEEP_WAKEUP_UNDEFINED, false, Reason::Other},
                        Case{ESP_RST_SW, ESP_SLEEP_WAKEUP_TIMER, false, Reason::Other}}) {
    fake_hw::resetReason = c.reset;
    fake_hw::wakeupCause = c.cause;
    fake_hw::usb = c.usb;
    EXPECT_EQ(gpio.getWakeupReason(), c.reason) << c.reset << " " << c.cause;
    EXPECT_FALSE(gpio.isTimerWake());
  }
}

TEST_F(WakeRouteTest, ACrashRestartIsRecognisedByItsResetReason) {
  const std::vector<int> crashes = {ESP_RST_PANIC, ESP_RST_CPU_LOCKUP, ESP_RST_INT_WDT,   ESP_RST_TASK_WDT,
                                    ESP_RST_WDT,   ESP_RST_BROWNOUT,   ESP_RST_PWR_GLITCH};
  for (const int reason : {ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_SW, ESP_RST_DEEPSLEEP, ESP_RST_EXT, ESP_RST_PANIC,
                           ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_BROWNOUT, ESP_RST_SDIO, ESP_RST_USB,
                           ESP_RST_PWR_GLITCH, ESP_RST_CPU_LOCKUP}) {
    fake_hw::resetReason = reason;
    EXPECT_EQ(gpio.isCrashRestart(), std::find(crashes.begin(), crashes.end(), reason) != crashes.end()) << reason;
  }
}

// A silent sync that is due: three hours and more since the last one, with a saved network.
class SilentSyncWakeTest : public WakeRouteTest {
 protected:
  void SetUp() override {
    WakeRouteTest::SetUp();
    attemptedAgo(FOUR_HOURS);
    savedNetwork();
    park();
  }

  // A silent wake, with a sync due, that the next start finds not ended.
  static void silentWakeRan() {
    silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false);
    silentSync::started(rawNow - FOUR_HOURS);
  }

  // The pins a sleep that keeps the clock leaves held, as the wake finds them.
  static void park() { sleepOps({true, true, THREE_HOURS}); }
};

TEST_F(SilentSyncWakeTest, ADueSyncRunsOnceAfterTheBatteryAndTheCardAndNeverReleasesThePanelPins) {
  fake_adc::feed({MV_50});
  fake_hw::nowMs = 1200;
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 1);
  EXPECT_EQ(syncRun.readsBefore, SAMPLES);
  EXPECT_EQ(syncRun.mountsBefore, 1);
  EXPECT_LT(indexOf(fake_hw::ops, "release 12"), indexOf(fake_hw::ops, "wake"));
  EXPECT_LT(indexOf(fake_hw::ops, "wake"), indexOf(fake_hw::ops, "sync"));
  for (const char* op : {"release 21", "release 4", "probe", "spi"}) EXPECT_FALSE(has(op)) << op;
  EXPECT_EQ(gpio.getWakeupReason(), HalGPIO::WakeupReason::Timer);

  // The same battery reading is used for the sleep, and the attempt starts the next 3 hours.
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_EQ(fake_adc::reads, SAMPLES);
  EXPECT_EQ(fake::mounts, 1);
  EXPECT_TRUE(clock.holdLatch);
  EXPECT_EQ(clock.timerSeconds, static_cast<uint32_t>(THREE_HOURS));
  EXPECT_FALSE(has("release 21"));
}

TEST_F(SilentSyncWakeTest, ANormalSleepReadsTheBatteryAgain) {
  EXPECT_FALSE(timerWake());
  clockSleep::plan(/*bluetoothOff=*/true);
  fake_adc::feed({MV_50});
  clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_EQ(fake_adc::reads, SAMPLES);
}

TEST_F(SilentSyncWakeTest, ASyncThatIsNotDueDoesNotRun) {
  struct Case {
    const char* name;
    int64_t attemptedAgoS;
    bool screenSyncedAnHourAgo;
    uint32_t timer;
  };
  for (const Case& c :
       {Case{"attempt 1 h ago", 3600, false, 2 * 3600}, Case{"sync of a screen 1 h ago", FOUR_HOURS, true, 2 * 3600},
        Case{"attempt 2 h 54 min ago", 2 * 3600 + 54 * 60, false, 15 * 60}}) {
    SCOPED_TRACE(c.name);
    syncRun = FakeRun{};
    fake_store::loads = 0;
    attemptedAgo(c.attemptedAgoS);
    clockNow.synced = c.screenSyncedAnHourAgo;
    clockNow.lastSync = rawNow - 3600;
    EXPECT_FALSE(timerWake());
    EXPECT_EQ(syncRun.calls, 0);
    EXPECT_FALSE(has("sync"));
    EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).timerSeconds, c.timer);
    clockNow = timeSource::Snapshot{};
  }
}

TEST_F(SilentSyncWakeTest, ASyncFiveMinutesEarlyIsDueAndSecondsEarlyToo) {
  attemptedAgo(THREE_HOURS - 5 * 60);
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 1);
  syncRun = FakeRun{};
  attemptedAgo(THREE_HOURS - 5 * 60 - 1);
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
}

TEST_F(SilentSyncWakeTest, ALowBatteryOnBatteryTouchesNoCardNoStoreAndRunsNothing) {
  battery(MV_20);
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_EQ(fake::mounts, 0);
  EXPECT_EQ(fake_store::loads, 0);
  EXPECT_FALSE(has("release 12"));
  const auto cut = clockSleep::plan(/*bluetoothOff=*/true);
  expectCut(cut);
  EXPECT_EQ(fake_store::loads, 0);
  EXPECT_EQ(fake_adc::reads, 2 * SAMPLES);  // the low reading and its confirmation, taken once
  EXPECT_EQ(fake::mounts, 1);               // only for the clock log
}

TEST_F(SilentSyncWakeTest, OnUsbALowBatteryStillSyncs) {
  fake_hw::usb = true;
  for (const uint32_t mv : {MV_20, MV_3}) {
    SCOPED_TRACE(mv);
    syncRun = FakeRun{};
    fake::noteCalls = 0;
    park();
    battery(mv);
    EXPECT_FALSE(timerWake());
    EXPECT_EQ(syncRun.calls, 1);
    clockSleep::plan(/*bluetoothOff=*/true);
    attemptedAgo(FOUR_HOURS);
  }
}

TEST_F(SilentSyncWakeTest, AnUnknownBatterySyncs) {
  battery(0);
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 1);
}

TEST_F(SilentSyncWakeTest, ALowFirstReadingBelowFivePercentKeepsTheClockButStartsNoWifi) {
  fake_adc::feed({MV_3, MV_3, MV_3, MV_3, MV_3, MV_50});  // the reading with the radio off is fine
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
  const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_TRUE(clock.keepClock);
  EXPECT_EQ(clock.timerSeconds, static_cast<uint32_t>(THREE_HOURS));
}

TEST_F(SilentSyncWakeTest, WithoutASavedNetworkNothingRunsAndTheTimerIsThreeHours) {
  fake_store::saved.clear();
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_EQ(fake_store::loads, 1);
  EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).timerSeconds, static_cast<uint32_t>(THREE_HOURS));
}

TEST_F(SilentSyncWakeTest, ANormalSleepWithAnOverdueSyncAndASavedNetworkWakesInFifteenMinutes) {
  EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).timerSeconds, 15u * 60);
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_EQ(fake::mounts, 0) << "a normal sleep has the card";
}

TEST_F(SilentSyncWakeTest, AFailedRunAlsoWaitsThreeHours) {
  using syncProcess::Outcome;
  std::vector<std::optional<syncProcess::Report>> results{std::nullopt};
  for (const Outcome outcome :
       {Outcome::NO_WIFI, Outcome::FAILED, Outcome::UNFINISHED, Outcome::STOPPED, Outcome::DONE}) {
    syncProcess::Report report;
    report.outcome = outcome;
    results.push_back(report);
  }
  for (size_t i = 0; i < results.size(); ++i) {
    SCOPED_TRACE(i);
    syncRun = FakeRun{};
    syncRun.report = results[i];
    attemptedAgo(FOUR_HOURS);
    EXPECT_FALSE(timerWake());
    EXPECT_EQ(syncRun.calls, 1);
    EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).timerSeconds, static_cast<uint32_t>(THREE_HOURS));
  }
}

TEST_F(SilentSyncWakeTest, WithAutomaticSyncOffADueTimerWakeRunsNothingAndTheTimerIsThreeHours) {
  automaticSyncOn = false;
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).timerSeconds, static_cast<uint32_t>(THREE_HOURS));
}

TEST_F(SilentSyncWakeTest, WithAutomaticSyncOffANormalSleepWithAnOverdueSyncAlsoWaitsThreeHours) {
  automaticSyncOn = false;
  EXPECT_EQ(clockSleep::plan(/*bluetoothOff=*/true).timerSeconds, static_cast<uint32_t>(THREE_HOURS));
  EXPECT_EQ(syncRun.calls, 0);
}

TEST_F(SilentSyncWakeTest, APressDuringTheRunBootsAndCountsTheHoldFromThePress) {
  syncRun.spendMs = 12000;
  syncRun.pressAfterSpend = true;
  fake_hw::powerReleasedAtMs = 12000 + 200;  // let go after 200 ms
  EXPECT_TRUE(timerWake());
  EXPECT_EQ(syncRun.calls, 1);
  EXPECT_TRUE(syncRun.stopped);
  EXPECT_EQ(gpio.getWakeupReason(), HalGPIO::WakeupReason::PowerButton);
  const Ops& ops = fake_hw::ops;
  EXPECT_LT(indexOf(ops, "sync"), indexOf(ops, "release 21"));
  EXPECT_LT(indexOf(ops, "release 21"), indexOf(ops, "spi end"));
  EXPECT_LT(indexOf(ops, "spi end"), indexOf(ops, "probe"));
  EXPECT_LT(indexOf(ops, "probe"), indexOf(ops, "spi"));
  // The press came 12 s after the wake: a hold of 400 ms is counted from the press, not from the wake.
  EXPECT_FALSE(gpio.verifyPowerButtonWakeup(400));

  // The card is no longer waiting: a normal sleep mounts nothing.
  const int mounts = fake::mounts;
  clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_EQ(fake::mounts, mounts);
}

TEST_F(SilentSyncWakeTest, APressThatIsHeldPassesTheHoldCheck) {
  syncRun.spendMs = 12000;
  syncRun.pressAfterSpend = true;
  EXPECT_TRUE(timerWake());
  EXPECT_TRUE(gpio.verifyPowerButtonWakeup(400));
  EXPECT_GE(fake_hw::nowMs, 12400u);
}

TEST_F(SilentSyncWakeTest, APressAtTheStartOfTheWakeRunsNoSyncAndKeepsTheHoldFromTheStart) {
  fake_hw::powerPressed = true;
  fake_hw::nowMs = 100;
  battery(MV_50);
  EXPECT_TRUE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_EQ(fake_adc::reads, 0);
  fake_hw::nowMs = 300;
  fake_hw::powerReleasedAtMs = 350;
  EXPECT_FALSE(gpio.verifyPowerButtonWakeup(400));  // counted from the start, as before
}

TEST_F(SilentSyncWakeTest, ACrashInTheSyncSleepsAgainWithoutWifiEvenWhenOverdue) {
  for (const int reason : {ESP_RST_PANIC, ESP_RST_CPU_LOCKUP, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT,
                           ESP_RST_BROWNOUT, ESP_RST_PWR_GLITCH}) {
    SCOPED_TRACE(reason);
    syncRun = FakeRun{};
    fake_store::loads = 0;
    fake::mounts = 0;
    silentSync::detail::rtc = silentSync::Record{};
    silentWakeRan();
    park();
    EXPECT_FALSE(start(reason, ESP_SLEEP_WAKEUP_UNDEFINED));
    EXPECT_TRUE(silent);
    EXPECT_FALSE(has("probe"));
    EXPECT_FALSE(has("spi"));
    EXPECT_EQ(syncRun.calls, 0);
    EXPECT_EQ(fake_store::loads, 0);
    const auto clock = clockSleep::plan(/*bluetoothOff=*/true);
    EXPECT_TRUE(clock.holdLatch);
    EXPECT_EQ(clock.timerSeconds, static_cast<uint32_t>(THREE_HOURS));
    EXPECT_LT(indexOf(fake_hw::ops, "release 12"), indexOf(fake_hw::ops, "check panic"));
    EXPECT_LT(indexOf(fake_hw::ops, "check panic"), indexOf(fake_hw::ops, "log 50"));
    EXPECT_EQ(fake::mounts, 1);

    // The block stays through later timer wakes, and a normal start ends it.
    park();
    EXPECT_FALSE(timerWake());
    EXPECT_EQ(syncRun.calls, 0);
    clockSleep::plan(/*bluetoothOff=*/true);
    EXPECT_TRUE(start(ESP_RST_POWERON, ESP_SLEEP_WAKEUP_UNDEFINED));
    EXPECT_FALSE(silent);
    EXPECT_FALSE(silentSync::blocked());
  }
}

TEST_F(SilentSyncWakeTest, ACrashAfterTheRadioButBeforeTheSleepIsStillSilent) {
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 1);
  EXPECT_FALSE(start(ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED));
  EXPECT_TRUE(silent);
  EXPECT_TRUE(silentSync::blocked());
}

TEST_F(SilentSyncWakeTest, ACrashInAWakeWithoutASyncIsSilentToo) {
  attemptedAgo(3600);
  EXPECT_FALSE(timerWake());
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_FALSE(start(ESP_RST_BROWNOUT, ESP_SLEEP_WAKEUP_UNDEFINED));
  EXPECT_TRUE(silent);
}

TEST_F(SilentSyncWakeTest, ACrashAfterTheSleepWasPlannedOrAfterAPressIsAnOrdinaryOne) {
  EXPECT_FALSE(timerWake());
  clockSleep::plan(/*bluetoothOff=*/true);
  EXPECT_TRUE(start(ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED));

  attemptedAgo(FOUR_HOURS);
  syncRun.pressAfterSpend = true;
  EXPECT_TRUE(timerWake());
  EXPECT_EQ(syncRun.calls, 2);
  fake_hw::powerPressed = false;
  EXPECT_TRUE(start(ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED));
  EXPECT_FALSE(silent);
}

TEST_F(SilentSyncWakeTest, ABatteryCutStillWorksAfterACrash) {
  silentWakeRan();
  battery(MV_20);
  EXPECT_FALSE(start(ESP_RST_TASK_WDT, ESP_SLEEP_WAKEUP_UNDEFINED));
  expectCut(clockSleep::plan(/*bluetoothOff=*/true));
  EXPECT_EQ(fake::noteCalls, 1);
}

TEST_F(SilentSyncWakeTest, ACrashWithoutTheMarkerOrTheMarkerWithoutACrashIsANormalStart) {
  struct Case {
    const char* name;
    int reset;
    bool marker;
  };
  for (const Case& c : {Case{"panic, no marker", ESP_RST_PANIC, false}, Case{"power loss", ESP_RST_POWERON, true},
                        Case{"software restart", ESP_RST_SW, true}, Case{"usb", ESP_RST_USB, true},
                        Case{"brownout, no marker", ESP_RST_BROWNOUT, false}}) {
    SCOPED_TRACE(c.name);
    syncRun = FakeRun{};
    silentSync::detail::rtc = silentSync::Record{};
    attemptedAgo(FOUR_HOURS);
    if (c.marker) silentWakeRan();
    EXPECT_TRUE(start(c.reset, ESP_SLEEP_WAKEUP_UNDEFINED));
    EXPECT_FALSE(silent);
    EXPECT_TRUE(has("probe"));
    EXPECT_EQ(syncRun.calls, 0);
    EXPECT_FALSE(silentSync::blocked());
  }
}

TEST_F(SilentSyncWakeTest, ASecondRestartAfterACrashIsNotSilentAgain) {
  silentWakeRan();
  EXPECT_FALSE(start(ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED));
  EXPECT_TRUE(silent);
  EXPECT_TRUE(start(ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED));
  EXPECT_FALSE(silent);
}

TEST_F(SilentSyncWakeTest, ACrashRestartWithAPressBootsAsAPowerButtonWake) {
  silentWakeRan();
  fake_hw::powerPressed = true;
  EXPECT_TRUE(start(ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED));
  EXPECT_TRUE(silent);
  EXPECT_EQ(gpio.getWakeupReason(), HalGPIO::WakeupReason::PowerButton);
  EXPECT_FALSE(silentSync::blocked()) << "a normal wake ends the block";
}

TEST_F(SilentSyncWakeTest, WithThePolicyOffNothingIsReadAndTheSleepIsAsToday) {
  fake::keepsClock = false;
  fake_adc::feed({MV_20});
  EXPECT_FALSE(timerWake());
  EXPECT_TRUE(silent);
  EXPECT_EQ(syncRun.calls, 0);
  EXPECT_EQ(fake_adc::reads, 0);
  EXPECT_EQ(fake_store::loads, 0);
  EXPECT_EQ(fake::mounts, 0);
  expectCut(clockSleep::plan(/*bluetoothOff=*/true));
  EXPECT_EQ(fake_store::loads, 0);
  EXPECT_EQ(fake::mounts, 0);
}
