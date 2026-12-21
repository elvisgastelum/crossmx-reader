// The sleep policy: whether to keep the clock through sleep, for how long, and whether Wi-Fi may start.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "SleepPolicy.h"

using namespace sleepPolicy;

namespace {

Battery known(const uint8_t percent) { return Battery{true, percent}; }
Battery unknown() { return Battery{}; }

// A device that keeps the clock: setting on, X4, 50% on battery, no saved network, no sync yet.
Inputs base() {
  Inputs in;
  in.keepClockSetting = true;
  in.board = Board::X4;
  in.battery = known(50);
  return in;
}

Inputs with(void (*change)(Inputs&)) {
  Inputs in = base();
  change(in);
  return in;
}

Decision D(const bool keepClock = false, const bool holdLatch = false, const uint32_t timerSeconds = 0,
           const bool wifi = false, const bool batteryLow = false) {
  Decision d;
  d.keepClock = keepClock;
  d.holdLatch = holdLatch;
  d.timerSeconds = timerSeconds;
  d.wifiAllowed = wifi;
  d.batteryLow = batteryLow;
  return d;
}

struct Row {
  std::string name;
  Inputs in;
  Decision want;
};

void expectDecision(const Row& row) {
  SCOPED_TRACE(row.name);
  const Decision got = decide(row.in);
  EXPECT_EQ(got.keepClock, row.want.keepClock);
  EXPECT_EQ(got.holdLatch, row.want.holdLatch);
  EXPECT_EQ(got.timerSeconds, row.want.timerSeconds);
  EXPECT_EQ(got.wifiAllowed, row.want.wifiAllowed);
  EXPECT_EQ(got.batteryLow, row.want.batteryLow);
}

constexpr uint32_t H = 60 * 60;

}  // namespace

TEST(SleepPolicyTest, DefaultsOnlyInputsCutAsToday) { expectDecision({"defaults only", Inputs{}, D()}); }

TEST(SleepPolicyTest, LevelRulesOnBattery) {
  const std::vector<Row> rows = {
      {"21% keeps", with([](Inputs& i) { i.battery = known(21); }), D(true, true, SYNC_INTERVAL_S)},
      {"100% keeps", with([](Inputs& i) { i.battery = known(100); }), D(true, true, SYNC_INTERVAL_S)},
      {"20% confirmed by radio off cuts", with([](Inputs& i) {
         i.battery = known(20);
         i.radioOff = known(20);
       }),
       D(false, false, 0, false, true)},
      {"19% confirmed cuts", with([](Inputs& i) {
         i.battery = known(19);
         i.radioOff = known(19);
       }),
       D(false, false, 0, false, true)},
      {"0% confirmed cuts", with([](Inputs& i) {
         i.battery = known(0);
         i.radioOff = known(0);
       }),
       D(false, false, 0, false, true)},
      {"low then radio off 21% keeps and is not low", with([](Inputs& i) {
         i.battery = known(20);
         i.radioOff = known(21);
         i.wasLow = true;
       }),
       D(true, true, SYNC_INTERVAL_S)},
      {"low then radio off unknown, wasLow false: keeps, not low", with([](Inputs& i) { i.battery = known(20); }),
       D(true, true, SYNC_INTERVAL_S)},
      {"low then radio off unknown, wasLow true: keeps, stays low", with([](Inputs& i) {
         i.battery = known(20);
         i.wasLow = true;
       }),
       D(true, true, SYNC_INTERVAL_S, false, true)},
      {"unknown level, wasLow false: keeps", with([](Inputs& i) { i.battery = unknown(); }),
       D(true, true, SYNC_INTERVAL_S)},
      {"unknown level, wasLow true: keeps with the latch, stays low", with([](Inputs& i) {
         i.battery = unknown();
         i.wasLow = true;
       }),
       D(true, true, SYNC_INTERVAL_S, false, true)},
      {"unknown level ignores the radio-off reading", with([](Inputs& i) {
         i.battery = unknown();
         i.radioOff = known(5);
       }),
       D(true, true, SYNC_INTERVAL_S)},
      {"known >20% ignores the radio-off reading", with([](Inputs& i) {
         i.battery = known(50);
         i.radioOff = known(5);
         i.wasLow = true;
       }),
       D(true, true, SYNC_INTERVAL_S)},
  };
  for (const Row& r : rows) expectDecision(r);
}

TEST(SleepPolicyTest, UsbKeepsTheClockAtAnyLevel) {
  const std::vector<Row> rows = {
      {"USB 0% confirmed: keeps, no latch", with([](Inputs& i) {
         i.usbPower = true;
         i.battery = known(0);
         i.radioOff = known(0);
       }),
       D(true, false, SYNC_INTERVAL_S, false, true)},
      {"USB 20% confirmed: keeps, no latch", with([](Inputs& i) {
         i.usbPower = true;
         i.battery = known(20);
         i.radioOff = known(20);
       }),
       D(true, false, SYNC_INTERVAL_S, false, true)},
      {"USB 21%: keeps with the latch", with([](Inputs& i) {
         i.usbPower = true;
         i.battery = known(21);
       }),
       D(true, true, SYNC_INTERVAL_S, false)},
      {"USB 100%: keeps with the latch", with([](Inputs& i) {
         i.usbPower = true;
         i.battery = known(100);
       }),
       D(true, true, SYNC_INTERVAL_S, false)},
      {"USB unknown level, wasLow false: latch held", with([](Inputs& i) {
         i.usbPower = true;
         i.battery = unknown();
       }),
       D(true, true, SYNC_INTERVAL_S, false)},
      {"USB unknown level, wasLow true: no latch", with([](Inputs& i) {
         i.usbPower = true;
         i.battery = unknown();
         i.wasLow = true;
       }),
       D(true, false, SYNC_INTERVAL_S, false, true)},
  };
  for (const Row& r : rows) expectDecision(r);
}

TEST(SleepPolicyTest, SettingOffOrOtherBoardCutsAsToday) {
  for (const bool usb : {false, true}) {
    const std::string where = usb ? " on USB" : " on battery";
    Inputs off = base();
    off.keepClockSetting = false;
    off.usbPower = usb;
    expectDecision({"setting off" + where, off, D()});
    for (const Board b : {Board::Other, Board::Unsure}) {
      Inputs in = base();
      in.board = b;
      in.usbPower = usb;
      expectDecision({std::string(b == Board::Other ? "X3/other board" : "unsure board") + where, in, D()});
    }
  }
}

TEST(SleepPolicyTest, CutAsTodayStillFillsBatteryLow) {
  Inputs in = base();
  in.keepClockSetting = false;
  in.battery = known(10);
  in.radioOff = known(10);
  expectDecision({"setting off, confirmed low", in, D(false, false, 0, false, true)});
}

TEST(SleepPolicyTest, TimerFollowsTheLastSyncAttempt) {
  struct Case {
    const char* name;
    uint32_t since;
    uint32_t timerWithWifi;
    uint32_t timerWithoutWifi;
  };
  const Case cases[] = {
      {"attempt 0 s ago", 0, SYNC_INTERVAL_S, SYNC_INTERVAL_S},
      {"attempt 1 h ago", H, 2 * H, 2 * H},
      {"attempt exactly 2h45 ago", 2 * H + 45 * 60, MIN_TIMER_S, MIN_TIMER_S},
      {"attempt 2h50 ago: at least the minimum", 2 * H + 50 * 60, MIN_TIMER_S, MIN_TIMER_S},
      {"attempt exactly 3 h ago is overdue", 3 * H, MIN_TIMER_S, SYNC_INTERVAL_S},
      {"never attempted is overdue", NEVER, MIN_TIMER_S, SYNC_INTERVAL_S},
  };
  for (const Case& c : cases) {
    Inputs in = base();
    in.secondsSinceSyncAttempt = c.since;
    in.savedWifi = true;
    expectDecision({std::string(c.name) + ", saved Wi-Fi", in, D(true, true, c.timerWithWifi, true)});
    in.savedWifi = false;
    expectDecision({std::string(c.name) + ", no saved Wi-Fi", in, D(true, true, c.timerWithoutWifi, false)});
  }
}

TEST(SleepPolicyTest, WifiAllowedByLevelPowerAndNetwork) {
  const std::vector<Row> rows = {
      {"4% on battery with saved Wi-Fi: no Wi-Fi, long timer", with([](Inputs& i) {
         i.battery = known(4);
         i.savedWifi = true;
       }),
       D(true, true, SYNC_INTERVAL_S)},
      {"5% on battery with saved Wi-Fi: Wi-Fi, short timer", with([](Inputs& i) {
         i.battery = known(5);
         i.savedWifi = true;
       }),
       D(true, true, MIN_TIMER_S, true)},
      {"4% on USB with saved Wi-Fi: Wi-Fi", with([](Inputs& i) {
         i.battery = known(4);
         i.usbPower = true;
         i.savedWifi = true;
       }),
       D(true, true, MIN_TIMER_S, true)},
      {"5% on USB without saved network: no Wi-Fi", with([](Inputs& i) {
         i.battery = known(5);
         i.usbPower = true;
       }),
       D(true, true, SYNC_INTERVAL_S)},
      {"unknown level with saved Wi-Fi: Wi-Fi", with([](Inputs& i) {
         i.battery = unknown();
         i.savedWifi = true;
       }),
       D(true, true, MIN_TIMER_S, true)},
  };
  for (const Row& r : rows) expectDecision(r);
}

TEST(SleepPolicyTest, WifiAllowedFunctionTable) {
  struct Case {
    const char* name;
    Battery battery;
    bool usb;
    bool saved;
    bool want;
  };
  const Case cases[] = {
      {"4% battery saved", known(4), false, true, false},
      {"5% battery saved", known(5), false, true, true},
      {"4% USB saved", known(4), true, true, true},
      {"5% battery no network", known(5), false, false, false},
      {"100% USB no network", known(100), true, false, false},
      {"unknown battery saved", unknown(), false, true, true},
      {"unknown battery no network", unknown(), false, false, false},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    EXPECT_EQ(wifiAllowed(c.battery, c.usb, c.saved), c.want);
  }
}

TEST(SleepPolicyTest, NeedsSecondReadingOnlyForKnownLowLevels) {
  EXPECT_FALSE(needsSecondReading(unknown()));
  EXPECT_FALSE(needsSecondReading(known(21)));
  EXPECT_TRUE(needsSecondReading(known(20)));
  EXPECT_TRUE(needsSecondReading(known(0)));
}
