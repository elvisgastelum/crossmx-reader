// "Keep clock during sleep" off: the firmware must behave as it did before the setting existed.
//
// PolicyOffFlow runs the scenarios of Scenarios.cpp on the current code and compares every line with Baseline.inc, the
// same scenarios on commit 69c6f563 (record_baseline.sh). PolicyOffNow checks what the baseline cannot show: the new
// code that must stay out of the way (the clock log, the correction file, the sleep timer, the "Syncing device" page).
#include <Arduino.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <TrustedTime.h>
#include <WifiCredentialStore.h>
#include <esp_sleep.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "Firmware.h"
#include "Scenarios.h"
#include "readingstats/LocalStats.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/dating/UploadDating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/ClockSleep.h"
#include "readingstats/power/ClockSyncRun.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/power/SplashRule.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/WakeRoute.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {
int syncRuns = 0;
}  // namespace

// The clock sync has its own test (silent_sync/, wake_splash/). Here it only must not be asked.
clockSyncRun::Result clockSyncRun::run(const Options&) {
  ++syncRuns;
  return clockSyncRun::Result::SYNCED;
}

namespace {
using Ops = std::vector<std::string>;

// "group.case = result", as Scenarios.cpp prints them: the output of commit 69c6f563. Never edit it by hand.
const char* const BASELINE[] = {
#include "Baseline.inc"
};
constexpr size_t BASELINE_COUNT = sizeof(BASELINE) / sizeof(BASELINE[0]);

struct Line {
  std::string name;
  std::string result;
};

Line split(const std::string& line) {
  const size_t at = line.find(" = ");
  return at == std::string::npos ? Line{line, ""} : Line{line.substr(0, at), line.substr(at + 3)};
}

bool inGroup(const std::string& name, const std::string& group) {
  return name.compare(0, group.size() + 1, group + ".") == 0;
}

// A confirmed X4 with the setting off, as the real policy answers it.
void settingOff() {
  fake_hw::deviceOverride = 1;
  gpio = HalGPIO();
  gpio.begin();
  SETTINGS.keepClockInSleep = 0;
  fake::keepsClock = clockPolicy::fromSettings();
}

// The scenarios on the current code with the setting off.
const std::vector<Line>& current() {
  static const std::vector<Line> lines = [] {
    settingOff();
    EXPECT_FALSE(fake::keepsClock);
    std::vector<Line> out;
    for (const std::string& line : policyOffScenarios()) out.push_back(split(line));
    return out;
  }();
  return lines;
}

// Every baseline line of the group is in the current output with the same result, and no line is new.
void expectGroup(const std::string& group) {
  std::map<std::string, std::string> now;
  for (const Line& line : current()) now[line.name] = line.result;
  size_t compared = 0;
  std::vector<std::string> known;
  for (const char* text : BASELINE) {
    const Line line = split(text);
    if (!inGroup(line.name, group)) continue;
    ++compared;
    known.push_back(line.name);
    const auto found = now.find(line.name);
    if (found == now.end()) {
      ADD_FAILURE() << "line is missing: " << line.name;
      continue;
    }
    EXPECT_EQ(found->second, line.result) << "differs from the baseline: " << line.name;
  }
  EXPECT_GT(compared, 0u) << "no baseline line for group " << group;
  for (const auto& entry : now) {
    if (inGroup(entry.first, group) && std::find(known.begin(), known.end(), entry.first) == known.end()) {
      ADD_FAILURE() << "line is not in the baseline: " << entry.first;
    }
  }
}

bool has(const Ops& ops, const std::string& op) { return std::find(ops.begin(), ops.end(), op) != ops.end(); }
bool hasPrefix(const Ops& ops, const std::string& prefix) {
  return std::any_of(ops.begin(), ops.end(),
                     [&](const std::string& op) { return op.compare(0, prefix.size(), prefix) == 0; });
}
}  // namespace

TEST(PolicyOffFlow, SleepIsAsItWas) { expectGroup("sleep"); }
TEST(PolicyOffFlow, WakeIsAsItWas) { expectGroup("wake"); }
TEST(PolicyOffFlow, ClockTextIsAsItWas) { expectGroup("clock"); }
TEST(PolicyOffFlow, ManualClockIsAsItWas) { expectGroup("manual"); }
TEST(PolicyOffFlow, SessionsAreAsTheyWere) { expectGroup("sessions"); }
TEST(PolicyOffFlow, BackgroundDatingIsAsItWas) { expectGroup("dating"); }
TEST(PolicyOffFlow, UploadDatingIsAsItWas) { expectGroup("upload"); }

TEST(PolicyOffFlow, EveryBaselineLineIsRunOnce) {
  ASSERT_EQ(current().size(), BASELINE_COUNT);
  for (size_t i = 0; i < BASELINE_COUNT; ++i) EXPECT_EQ(current()[i].name, split(BASELINE[i]).name) << "line " << i;
}

// The comparison can fail: with the setting on, the same scenarios differ from the baseline.
TEST(PolicyOffFlow, TheSettingOnChangesTheScenarios) {
  gpio = HalGPIO();
  fake_hw::deviceOverride = 1;
  gpio.begin();
  SETTINGS.keepClockInSleep = 1;
  fake::keepsClock = clockPolicy::fromSettings();
  ASSERT_TRUE(fake::keepsClock);
  const std::vector<std::string> on = policyOffScenarios();
  fake::keepsClock = false;
  SETTINGS.keepClockInSleep = 0;
  ASSERT_EQ(on.size(), BASELINE_COUNT);
  size_t different = 0;
  for (size_t i = 0; i < BASELINE_COUNT; ++i) different += on[i] != BASELINE[i];
  EXPECT_GT(different, 0u);
}

class PolicyOffNow : public ::testing::Test {
 protected:
  static constexpr int64_t AT = 1800036000;
  static constexpr uint32_t FULL = 2100;  // millivolts at the pin of a full battery

  void SetUp() override {
    policyOffReset();
    fake_store::saved.clear();
    fake_store::loads = 0;
    silentSync::detail::rtc = silentSync::Record{};
    splashRun::detail::rtc = splashRun::Record{};
    syncRuns = 0;
    fake::keepsClock = false;
    SETTINGS = CrossPointSettings{};
    settingOff();
    fake_hw::ops.clear();  // the start of the device
  }
  void TearDown() override {
    fake::keepsClock = false;
    SETTINGS = CrossPointSettings{};
  }

  static void saveNetwork() { fake_store::saved.push_back({"home", "pw"}); }

  // The time of a device that restored its saved time at the start: not a date it can trust.
  static void estimatedTime() {
    fake::now = AT - 100;
    fake::rawTime = AT;
  }

  // What a start, a clock boot and a sleep ask of the hardware, storage and network.
  static Ops sleepOps(const bool wakeOnHeldButton) {
    fake_hw::ops.clear();
    try {
      firmware::sleep(wakeOnHeldButton, /*panelAwake=*/true);
    } catch (const Asleep&) {
    }
    return fake_hw::ops;
  }

  static void expectQuiet() {
    EXPECT_EQ(fake_adc::reads, 0) << "no battery reading";
    EXPECT_EQ(fake::noteCalls, 0) << "no time saved for a cut";
    EXPECT_EQ(fake::mounts, 0) << "no card mount";
    EXPECT_EQ(fake_store::loads, 0) << "no saved network read";
    EXPECT_EQ(syncRuns, 0) << "no clock sync";
  }
};

TEST_F(PolicyOffNow, TheSettingDecidesAtTheDeviceAnswer) {
  EXPECT_FALSE(clockPolicy::fromSettings());
  SETTINGS.keepClockInSleep = 1;
  EXPECT_TRUE(clockPolicy::fromSettings()) << "the setting on keeps the clock on a confirmed X4";
  for (const uint8_t override : {2, 0}) {  // an X3, and a detection that fell back to the X4
    fake_hw::deviceOverride = override;
    fake_hw::verdict = 0;
    gpio = HalGPIO();
    gpio.begin();
    EXPECT_FALSE(clockPolicy::fromSettings()) << "override " << static_cast<int>(override);
  }
}

TEST_F(PolicyOffNow, EverySleepIsTheCutOfToday) {
  for (const bool usb : {false, true}) {
    for (const uint32_t millivolts : {0u, 1760u, 1870u, 1872u, 1910u, FULL}) {
      for (const bool wifi : {false, true}) {
        for (const bool bluetoothOff : {true, false}) {
          for (const bool held : {false, true}) {
            SetUp();
            fake_hw::usb = usb;
            fake_adc::feed({millivolts});
            if (wifi) saveNetwork();
            const HalPowerManager::ClockSleep plan = clockSleep::plan(bluetoothOff);
            const std::string what = "usb " + std::to_string(usb) + ", " + std::to_string(millivolts) + " mV, wifi " +
                                     std::to_string(wifi) + ", bluetooth off " + std::to_string(bluetoothOff);
            EXPECT_FALSE(plan.keepClock) << what;
            EXPECT_FALSE(plan.holdLatch) << what;
            EXPECT_EQ(plan.timerSeconds, 0u) << what;
            EXPECT_TRUE(fake_hw::ops.empty()) << what;
            expectQuiet();

            const Ops ops = sleepOps(held);
            EXPECT_FALSE(hasPrefix(ops, "timer")) << what;
            EXPECT_FALSE(has(ops, "high 13")) << "GPIO13 is not held high: " << what;
            EXPECT_TRUE(has(ops, "low 13") && has(ops, "hold 13")) << what;
            EXPECT_EQ(has(ops, "arm"), held) << what;
            expectQuiet();
          }
        }
      }
    }
  }
}

TEST_F(PolicyOffNow, TheSleepPolicyNeverKeepsTheClock) {
  using sleepPolicy::Battery;
  const Battery batteries[] = {{false, 0}, {true, 0},  {true, 4},  {true, 5},
                               {true, 19}, {true, 20}, {true, 21}, {true, 100}};
  const uint32_t elapsed[] = {0,
                              1,
                              sleepPolicy::SYNC_INTERVAL_S - 1,
                              sleepPolicy::SYNC_INTERVAL_S,
                              sleepPolicy::SYNC_INTERVAL_S + 1,
                              24 * 3600,
                              sleepPolicy::NEVER};
  size_t decisions = 0;
  for (const auto board : {sleepPolicy::Board::Unsure, sleepPolicy::Board::X4, sleepPolicy::Board::Other}) {
    for (const Battery& battery : batteries) {
      for (const Battery& radioOff : batteries) {
        for (const bool usb : {false, true}) {
          for (const bool wifi : {false, true}) {
            for (const bool wasLow : {false, true}) {
              for (const uint32_t seconds : elapsed) {
                sleepPolicy::Inputs in;
                in.keepClockSetting = false;
                in.board = board;
                in.battery = battery;
                in.radioOff = radioOff;
                in.usbPower = usb;
                in.savedWifi = wifi;
                in.wasLow = wasLow;
                in.secondsSinceSyncAttempt = seconds;
                const sleepPolicy::Decision decision = sleepPolicy::decide(in);
                ++decisions;
                if (decision.keepClock || decision.holdLatch || decision.timerSeconds != 0 || decision.wifiAllowed) {
                  ADD_FAILURE() << "board " << static_cast<int>(board) << " battery " << battery.known << "/"
                                << static_cast<int>(battery.percent) << " usb " << usb << " wifi " << wifi
                                << " elapsed " << seconds;
                  return;
                }
              }
            }
          }
        }
      }
    }
  }
  EXPECT_GT(decisions, 1000u);
}

TEST_F(PolicyOffNow, NoStartIsSilentAndEveryStartProbesThePanel) {
  for (const bool crash : {false, true}) {
    silentSync::detail::rtc = silentSync::Record{};
    EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, crash));
  }
  for (const bool pressed : {false, true}) {
    EXPECT_EQ(wakeRoute::route(/*silent=*/false, pressed), wakeRoute::Route::Boot);
  }
  EXPECT_TRUE(wakeRoute::probesPanel(wakeRoute::Route::Boot));
  // A start with the cause of each wake in the scenarios probes the panel and never reaches the silent sync.
  for (const int reset : {ESP_RST_POWERON, ESP_RST_SW, ESP_RST_DEEPSLEEP, ESP_RST_PANIC}) {
    SetUp();
    fake_hw::resetReason = reset;
    fake_hw::wakeupCause = reset == ESP_RST_DEEPSLEEP ? ESP_SLEEP_WAKEUP_GPIO : ESP_SLEEP_WAKEUP_UNDEFINED;
    firmware::start();
    EXPECT_TRUE(has(fake_hw::ops, "probe")) << reset;
    EXPECT_TRUE(has(fake_hw::ops, "spi")) << reset;
    expectQuiet();
  }
}

TEST_F(PolicyOffNow, ALeftOverTimerWakeSleepsAgainAtOnce) {
  // The timer a sleep armed before the setting was turned off: the device checks nothing and cuts the power.
  saveNetwork();
  fake_adc::feed({FULL});
  fake_hw::resetReason = ESP_RST_DEEPSLEEP;
  fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_TIMER;
  fake_hw::ops.clear();
  EXPECT_THROW(firmware::start(), Asleep);
  EXPECT_FALSE(has(fake_hw::ops, "probe"));
  EXPECT_FALSE(has(fake_hw::ops, "spi"));
  EXPECT_FALSE(hasPrefix(fake_hw::ops, "timer"));
  ASSERT_GE(fake_hw::ops.size(), 5u);
  EXPECT_EQ(Ops(fake_hw::ops.end() - 5, fake_hw::ops.end()), (Ops{"low 13", "hold 13", "rails", "arm", "sleep"}));
  expectQuiet();
}

// Sleep, wake and sync cycles leave the SD card, the clock log and the correction file alone.
TEST_F(PolicyOffNow, TheClockLogAndTheCorrectionFileAreNeverUsed) {
  const std::string steps = stepLog::PATH;
  fake::add(steps, "kept as it is");
  const std::string before = fake::contents(steps);
  const auto files = fake::files.size();
  saveNetwork();
  fake_adc::feed({FULL});
  fake::opened.clear();

  for (int cycle = 0; cycle < 3; ++cycle) {
    fake_hw::resetReason = ESP_RST_DEEPSLEEP;
    fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_GPIO;
    firmware::start();
    firmware::bootClock();
    const int64_t raw = AT + cycle * 40 * 3600;  // a sync every 40 hours, so each one steps the clock
    fake::now = raw;
    fake::rawTime = raw;
    timeSource::beginStep();
    timeSource::recordStep(raw - 90, raw);
    manualClock::poll();
    dating::pollBackground(1000);
    EXPECT_FALSE(timeSource::hasPendingCorrections());
    sleepOps(/*wakeOnHeldButton=*/false);
  }
  expectQuiet();
  EXPECT_EQ(fake::files.size(), files) << "nothing is written";
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(fake::contents(steps), before);
  EXPECT_EQ(std::count(fake::opened.begin(), fake::opened.end(), steps), 0);

  // Dating held sessions and reading the stats do not look at the correction file either.
  const uint32_t span = timeSource::snapshot().span;
  for (int i = 0; i < 3; ++i) {
    heldSessions::Held held;
    held.rawStart = AT + i * 100;
    held.span = span;
    held.rawEnd = held.rawStart + 60;
    held.seconds = 60;
    held.pages = 5;
    char hex[33];
    snprintf(hex, sizeof(hex), "%032d", i + 1);
    heldSessions::docFromHex(hex, held.logDoc);
    ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED);
  }
  dating::dateAndPublish();
  const auto summary = std::make_unique<StatsCache::Summary>();
  localStats::load(*summary);
  EXPECT_EQ(fake::contents(steps), before);
  EXPECT_EQ(std::count(fake::opened.begin(), fake::opened.end(), steps), 0) << "never read";
  EXPECT_EQ(fake::files.count(stepLog::TEMP_PATH), 0u);
  EXPECT_EQ(fake::files.count(stepLog::BACKUP_PATH), 0u);
  expectQuiet();

  // With the setting on the same sleep reads the battery and writes the clock log: the counters work.
  fake::keepsClock = true;
  fake_adc::feed({FULL});
  sleepOps(/*wakeOnHeldButton=*/false);
  EXPECT_GT(fake_adc::reads, 0);
  EXPECT_GT(fake::mutations, 0);
}

// The pure rule. TheSplashRunDoesNothing checks the guard the device runs first.
TEST_F(PolicyOffNow, TheSplashNeverShows) {
  using timeState::State;
  size_t combinations = 0;
  for (const bool userWake : {false, true}) {
    for (const auto board : {sleepPolicy::Board::Unsure, sleepPolicy::Board::X4, sleepPolicy::Board::Other}) {
      for (const State time : {State::Trusted, State::Estimated, State::NeverSynced}) {
        for (const uint32_t seconds : {0u, splashRule::INTERVAL_S - 1, splashRule::INTERVAL_S, sleepPolicy::NEVER}) {
          for (const bool wifi : {false, true}) {
            for (const uint8_t percent : {0, 4, 5, 20, 100}) {
              for (const bool usb : {false, true}) {
                splashRule::Inputs in;
                in.userWake = userWake;
                in.keepClockSetting = false;
                in.board = board;
                in.time = time;
                in.secondsSinceAttempt = seconds;
                in.savedWifi = wifi;
                in.battery = {true, percent};
                in.usbPower = usb;
                ++combinations;
                if (splashRule::shows(in)) {
                  ADD_FAILURE() << "shows: wake " << userWake << " board " << static_cast<int>(board) << " time "
                                << static_cast<int>(time) << " seconds " << seconds << " wifi " << wifi << " battery "
                                << static_cast<int>(percent) << " usb " << usb;
                  return;
                }
              }
            }
          }
        }
      }
    }
  }
  EXPECT_GT(combinations, 1000u);
  // With the setting on the rule shows for one of them, so the loop above is not empty.
  splashRule::Inputs in;
  in.userWake = true;
  in.keepClockSetting = true;
  in.board = sleepPolicy::Board::X4;
  in.time = State::Estimated;
  in.savedWifi = true;
  in.battery = {true, 100};
  EXPECT_TRUE(splashRule::shows(in));
}

TEST_F(PolicyOffNow, TheSplashRunDoesNothing) {
  estimatedTime();
  saveNetwork();
  fake_adc::feed({FULL});
  ASSERT_EQ(timeState::now().state, timeState::State::Estimated);
  EXPECT_FALSE(splashRun::start(/*userWake=*/true));
  EXPECT_EQ(fake::files.count(splashRun::MARKER_PATH), 0u) << "no marker file";
  EXPECT_EQ(splashRun::detail::rtc.magic, 0u) << "no attempt noted";
  expectQuiet();

  // A marker left by an earlier run stays where it is and is not reported as a crash.
  fake::add(splashRun::MARKER_PATH, "\x01");
  EXPECT_FALSE(splashRun::takeMarker());
  EXPECT_EQ(fake::contents(splashRun::MARKER_PATH), "\x01");

  // The same inputs with the setting on do start the page and see the marker, so the cases above are real.
  fake::keepsClock = true;
  EXPECT_TRUE(splashRun::start(/*userWake=*/true));
  EXPECT_EQ(fake::files.count(splashRun::MARKER_PATH), 1u);
  EXPECT_GT(fake_adc::reads, 0);
  splashRun::ended();
  fake::add(splashRun::MARKER_PATH, "\x01");
  EXPECT_TRUE(splashRun::takeMarker());
  EXPECT_EQ(fake::files.count(splashRun::MARKER_PATH), 0u);
  EXPECT_EQ(syncRuns, 0) << "starting the page does not sync; the page does";
}
