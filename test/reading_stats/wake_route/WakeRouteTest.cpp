// Sleep and wake of the X4 with its clock kept running: which starts probe the panel, what a timer wake does, and
// the order of the pin calls. ClockSleep, SleepPolicy, HalGPIO and HalPowerManager are the real files.
#include <Arduino.h>
#include <BoardConfig.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <PowerManager.h>
#include <TrustedTime.h>
#include <XteinkDetect.h>
#include <esp_sleep.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "readingstats/power/ClockLog.h"
#include "readingstats/power/ClockSleep.h"
#include "readingstats/power/WakeRoute.h"
#include "readingstats/time/ClockPolicy.h"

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

namespace {
using Ops = std::vector<std::string>;
using wakeRoute::Route;

constexpr uint32_t MV_20 = 1870;  // at the pin; the X4 halves the battery voltage
constexpr uint32_t MV_21 = 1872;
constexpr uint32_t MV_50 = 1910;
constexpr int THREE_HOURS = 3 * 60 * 60;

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
    fake_hw::deviceOverride = 1;
    fake_hw::verdict = 0;
    fake_hw::resetReason = ESP_RST_POWERON;
    fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_UNDEFINED;
    gpio = HalGPIO();
    battery(MV_50);
    // Leaves no pin parked and no low battery remembered, whatever ran before.
    gpio.begin();
    clockSleep::plan(/*bluetoothOff=*/true);
    sleepOps({});
    fake::noteCalls = 0;
    fake_hw::ops.clear();
  }

  static void battery(const uint32_t mv) { fake_adc::feed({mv}); }

  static void deviceIs(const uint8_t deviceOverride, const freeink::XteinkVerdict verdict) {
    fake_hw::deviceOverride = deviceOverride;
    fake_hw::verdict = static_cast<int>(verdict);
    HalPowerManager::releaseParkedPins();  // as every normal start does
    gpio = HalGPIO();
    gpio.begin();
    fake_hw::ops.clear();
  }

  // What setup() does on a timer wake, up to its decision.
  static bool timerWake() {
    fake_hw::resetReason = ESP_RST_DEEPSLEEP;
    fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_TIMER;
    fake_hw::ops.clear();
    gpio = HalGPIO();
    HalPowerManager::restoreLatch();
    BoardConfig::holdPowerRails();
    gpio.begin(wakeRoute::probesPanel(wakeRoute::route(gpio.isTimerWake(), false)));
    return clockSleep::timerWakeBoots();
  }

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
