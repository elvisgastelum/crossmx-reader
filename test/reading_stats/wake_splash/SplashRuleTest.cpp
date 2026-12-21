// When the "Syncing device" page shows: one row that shows, and one row per condition that turns it off. The real
// SleepPolicy answers the Wi-Fi part.
#include <gtest/gtest.h>

#include <functional>

#include "readingstats/power/SplashRule.h"

namespace {

using sleepPolicy::Board;
using timeState::State;

splashRule::Inputs base() {
  splashRule::Inputs in;
  in.userWake = true;
  in.keepClockSetting = true;
  in.board = Board::X4;
  in.time = State::Drifting;
  in.secondsSinceAttempt = sleepPolicy::NEVER;
  in.savedWifi = true;
  in.battery = {true, 50};
  in.usbPower = false;
  return in;
}

struct Row {
  const char* name;
  std::function<void(splashRule::Inputs&)> change;
  bool shows;
};

}  // namespace

TEST(SplashRuleTest, EachConditionTurnsTheSplashOnOrOff) {
  const Row rows[] = {
      {"base", [](auto&) {}, true},
      {"not a user wake", [](auto& in) { in.userWake = false; }, false},
      {"X3 or another board", [](auto& in) { in.board = Board::Other; }, false},
      {"board not sure", [](auto& in) { in.board = Board::Unsure; }, false},
      {"setting off", [](auto& in) { in.keepClockSetting = false; }, false},
      {"no saved Wi-Fi", [](auto& in) { in.savedWifi = false; }, false},
      {"no saved Wi-Fi on USB",
       [](auto& in) {
         in.savedWifi = false;
         in.usbPower = true;
       },
       false},
      {"battery 4%", [](auto& in) { in.battery = {true, 4}; }, false},
      {"battery 5%", [](auto& in) { in.battery = {true, 5}; }, true},
      {"battery 4% on USB",
       [](auto& in) {
         in.battery = {true, 4};
         in.usbPower = true;
       },
       true},
      {"battery unknown", [](auto& in) { in.battery = {false, 0}; }, true},
      {"time trusted", [](auto& in) { in.time = State::Trusted; }, false},
      {"time drifting", [](auto& in) { in.time = State::Drifting; }, true},
      {"time estimated", [](auto& in) { in.time = State::Estimated; }, true},
      {"time never synced", [](auto& in) { in.time = State::NeverSynced; }, true},
      {"attempt 3 h - 1 s ago", [](auto& in) { in.secondsSinceAttempt = splashRule::INTERVAL_S - 1; }, false},
      {"attempt exactly 3 h ago", [](auto& in) { in.secondsSinceAttempt = splashRule::INTERVAL_S; }, true},
      {"attempt never", [](auto& in) { in.secondsSinceAttempt = sleepPolicy::NEVER; }, true},
  };
  for (const Row& row : rows) {
    SCOPED_TRACE(row.name);
    splashRule::Inputs in = base();
    row.change(in);
    EXPECT_EQ(splashRule::shows(in), row.shows);
  }
}

TEST(SplashRuleTest, WithTheSettingOffNothingShowsWhateverElseSays) {
  for (const bool userWake : {false, true}) {
    for (const Board board : {Board::Unsure, Board::X4, Board::Other}) {
      for (const State time : {State::Trusted, State::Drifting, State::Estimated, State::NeverSynced}) {
        for (const uint32_t since : {0u, splashRule::INTERVAL_S, sleepPolicy::NEVER}) {
          for (const bool usb : {false, true}) {
            splashRule::Inputs in = base();
            in.userWake = userWake;
            in.board = board;
            in.time = time;
            in.secondsSinceAttempt = since;
            in.usbPower = usb;
            in.keepClockSetting = false;
            EXPECT_FALSE(splashRule::shows(in));
          }
        }
      }
    }
  }
}
