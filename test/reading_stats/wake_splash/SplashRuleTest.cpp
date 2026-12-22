// When a wake shows the splash, on every kind of board. The real SleepPolicy answers the Wi-Fi part.
#include <gtest/gtest.h>

#include <functional>

#include "readingstats/power/SplashRule.h"

namespace {

using splashRule::Inputs;
constexpr uint32_t JUST_BEFORE = 2 * 3600 + 59 * 60;

Inputs base() {
  Inputs in;
  in.userWake = true;
  in.automaticSync = true;
  in.account = true;
  in.savedWifi = true;
  in.battery = {true, 50};
  return in;
}
Inputs chipBoard(const bool timeSet) {
  Inputs in = base();
  in.clockChip = true;
  in.chipTimeSet = timeSet;
  return in;
}
Inputs keptX4(const bool networkTime) {
  Inputs in = base();
  in.keepsClock = true;
  in.networkTime = networkTime;
  return in;
}
Inputs cutX4() {
  Inputs in = base();
  in.networkTime = true;  // SNTP may have run since the last start; the next sleep loses it
  return in;
}

struct Board {
  const char* name;
  Inputs in;
  bool measuresSleep;
  bool dueWithoutAccount;
};
const Board BOARDS[] = {
    {"chip board, time set", chipBoard(true), true, false},
    {"chip board, time not set", chipBoard(false), true, true},
    {"X4, clock kept", keptX4(true), true, false},
    {"X4, clock kept, but no network time since the power came on", keptX4(false), true, true},
    {"X4, clock not kept", cutX4(), false, true},
};

}  // namespace

TEST(SplashRuleTest, DueThreeHoursAfterTheLastSyncOrAlwaysWithoutAClockThatRunsInSleep) {
  for (const Board& board : BOARDS) {
    SCOPED_TRACE(board.name);
    Inputs in = board.in;
    for (const uint32_t seconds : {0u, JUST_BEFORE, splashRule::INTERVAL_S - 1}) {
      in.secondsSinceSync = seconds;
      EXPECT_EQ(splashRule::due(in), !board.measuresSleep) << seconds;
    }
    for (const uint32_t seconds : {splashRule::INTERVAL_S, splashRule::INTERVAL_S + 1, sleepPolicy::NEVER}) {
      in.secondsSinceSync = seconds;
      EXPECT_TRUE(splashRule::due(in)) << seconds;
    }
  }
}

TEST(SplashRuleTest, WithoutAnAccountOnlyAClockThatNeedsSettingMakesItDue) {
  for (const Board& board : BOARDS) {
    SCOPED_TRACE(board.name);
    Inputs in = board.in;
    in.account = false;
    EXPECT_EQ(splashRule::due(in), board.dueWithoutAccount);
    in.secondsSinceSync = JUST_BEFORE;
    EXPECT_EQ(splashRule::due(in), board.dueWithoutAccount && !board.measuresSleep);
  }
}

TEST(SplashRuleTest, EachOtherConditionTurnsItOffOnEveryBoard) {
  struct Row {
    const char* name;
    std::function<void(Inputs&)> change;
    bool due;
  };
  const Row rows[] = {
      {"base", [](Inputs&) {}, true},
      {"not a user wake", [](Inputs& in) { in.userWake = false; }, false},
      {"Automatic Sync off", [](Inputs& in) { in.automaticSync = false; }, false},
      {"no saved Wi-Fi", [](Inputs& in) { in.savedWifi = false; }, false},
      {"no saved Wi-Fi on USB",
       [](Inputs& in) {
         in.savedWifi = false;
         in.usbPower = true;
       },
       false},
      {"battery 4%", [](Inputs& in) { in.battery = {true, 4}; }, false},
      {"battery 5%", [](Inputs& in) { in.battery = {true, 5}; }, true},
      {"battery 4% on USB",
       [](Inputs& in) {
         in.battery = {true, 4};
         in.usbPower = true;
       },
       true},
      {"battery unknown", [](Inputs& in) { in.battery = {false, 0}; }, true},
  };
  for (const Board& board : BOARDS) {
    for (const Row& row : rows) {
      SCOPED_TRACE(std::string(board.name) + ", " + row.name);
      Inputs in = board.in;
      row.change(in);
      EXPECT_EQ(splashRule::due(in), row.due);
    }
  }
}
