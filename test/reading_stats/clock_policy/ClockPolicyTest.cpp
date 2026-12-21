// Which boards are offered the keep-clock setting, and what the device answer follows. ClockPolicy.cpp, HalGPIO and
// the board detection are the real files.
#include <Arduino.h>
#include <BoardConfig.h>
#include <HalGPIO.h>
#include <XteinkDetect.h>
#include <esp_sleep.h>
#include <gtest/gtest.h>

#include "CrossPointSettings.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/time/ClockPolicy.h"

namespace {
using sleepPolicy::Board;

class ClockPolicyTest : public ::testing::Test {
 protected:
  void SetUp() override {
    SETTINGS = CrossPointSettings();
    fake_hw::deviceOverride = 1;
    fake_hw::verdict = 0;
    fake_hw::resetReason = ESP_RST_POWERON;
    fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_UNDEFINED;
  }

  static void deviceIs(const uint8_t deviceOverride, const freeink::XteinkVerdict verdict) {
    fake_hw::deviceOverride = deviceOverride;
    fake_hw::verdict = static_cast<int>(verdict);
    gpio = HalGPIO();
    gpio.begin();
  }
};
}  // namespace

TEST_F(ClockPolicyTest, OnlyAConfirmedX4IsOffered) {
  EXPECT_TRUE(clockPolicy::offered(Board::X4));
  EXPECT_FALSE(clockPolicy::offered(Board::Unsure));
  EXPECT_FALSE(clockPolicy::offered(Board::Other));
}

TEST_F(ClockPolicyTest, TheClockKeepsRunningOnlyWithTheSettingOnAnOfferedBoard) {
  for (const Board board : {Board::X4, Board::Unsure, Board::Other}) {
    EXPECT_EQ(clockPolicy::keepsClock(true, board), board == Board::X4);
    EXPECT_FALSE(clockPolicy::keepsClock(false, board));
  }
}

TEST_F(ClockPolicyTest, TheSettingIsOnBeforeAnythingLoads) {
  EXPECT_EQ(SETTINGS.keepClockInSleep, 1);
  deviceIs(1, freeink::XteinkVerdict::Inconclusive);
  EXPECT_TRUE(clockPolicy::fromSettings()) << "a timer wake asks before the settings file is read";
}

TEST_F(ClockPolicyTest, AConfirmedX4FollowsTheSetting) {
  using freeink::XteinkVerdict;
  for (const auto& device : {std::pair<uint8_t, XteinkVerdict>{0, XteinkVerdict::X4Confirmed},
                             std::pair<uint8_t, XteinkVerdict>{1, XteinkVerdict::Inconclusive}}) {
    deviceIs(device.first, device.second);
    EXPECT_EQ(clockPolicy::board(), Board::X4);
    SETTINGS.keepClockInSleep = 1;
    EXPECT_TRUE(clockPolicy::fromSettings());
    SETTINGS.keepClockInSleep = 0;
    EXPECT_FALSE(clockPolicy::fromSettings());
  }
}

TEST_F(ClockPolicyTest, OtherBoardsAreNotOfferedEvenWithTheSettingOn) {
  using freeink::XteinkVerdict;
  struct Case {
    const char* name;
    uint8_t deviceOverride;
    XteinkVerdict verdict;
  };
  for (const Case& c : {Case{"unclear", 0, XteinkVerdict::Inconclusive}, Case{"X3 by probe", 0, XteinkVerdict::X3Confirmed},
                        Case{"X3 by override", 2, XteinkVerdict::Inconclusive}}) {
    SCOPED_TRACE(c.name);
    deviceIs(c.deviceOverride, c.verdict);
    SETTINGS.keepClockInSleep = 1;
    EXPECT_FALSE(clockPolicy::offered(clockPolicy::board()));
    EXPECT_FALSE(clockPolicy::fromSettings());
  }
}
