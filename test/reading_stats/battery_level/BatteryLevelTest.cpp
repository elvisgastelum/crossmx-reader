// HalPowerManager::readBatteryLevel() against the real lib/hal/HalPowerManager.cpp and the SDK's
// real BatteryMonitor.cpp, with the ADC scripted per call. The curve points are pinned here so a
// change to the SDK curve fails this test.
#include <Arduino.h>
#include <BoardConfig.h>
#include <PowerManager.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#include "HalPowerManager.h"

// HalPowerManager.cpp names these HalGPIO members in startDeepSleep(); nothing here calls them.
bool HalGPIO::isXteinkDevice() const { return true; }
bool HalGPIO::isConfirmedX4() const { return true; }

// The SDK's PowerManager is only reached from startDeepSleep().
namespace freeink {
bool PowerManager::armPowerButtonWakeup() { return true; }
void PowerManager::powerDownRailsForSleep() {}
void PowerManager::deepSleep() { std::abort(); }
void PowerManager::deepSleepUntilPowerButton() { std::abort(); }
}  // namespace freeink

namespace {
constexpr uint8_t UNCHANGED = 77;

class BatteryLevelTest : public ::testing::Test {
 protected:
  HalPowerManager power;

  void SetUp() override {
    BoardConfig::ACTIVE.batteryDividerMultiplier = 1.0f;  // ADC mV == battery mV, so odd values work
    fake_adc::feed({});
  }

  // Feeds `mv` for all five samples and returns the level, or -1 when it is unknown.
  int levelAt(uint32_t mv) {
    fake_adc::feed({mv, mv, mv, mv, mv});
    uint8_t percent = UNCHANGED;
    return power.readBatteryLevel(percent) ? percent : -1;
  }

  // Feeds exactly these five samples.
  int levelOf(std::vector<uint32_t> samples) {
    fake_adc::feed(std::move(samples));
    uint8_t percent = UNCHANGED;
    return power.readBatteryLevel(percent) ? percent : -1;
  }
};
}  // namespace

TEST_F(BatteryLevelTest, ResolvesOnePercentBetweenCurvePoints) {
  EXPECT_EQ(levelAt(3740), 20);
  EXPECT_EQ(levelAt(3739), 19);
  EXPECT_EQ(levelAt(3743), 21);
  EXPECT_EQ(levelAt(3749), 23);
}

TEST_F(BatteryLevelTest, EveryCurvePointIsItsNotch) {
  const uint32_t points[11] = {3450, 3680, 3740, 3770, 3790, 3820, 3870, 3920, 3980, 4060, 4200};
  for (int i = 0; i < 11; ++i) {
    EXPECT_EQ(levelAt(points[i]), i * 10) << points[i] << " mV";
  }
}

TEST_F(BatteryLevelTest, ClampsBelowEmptyAndAboveFull) {
  EXPECT_EQ(levelAt(3449), 0);
  EXPECT_EQ(levelAt(3000), 0);
  EXPECT_EQ(levelAt(4300), 100);
}

TEST_F(BatteryLevelTest, NeverDecreasesAsVoltageRises) {
  int previous = 0;
  for (uint32_t mv = 3300; mv <= 4300; ++mv) {
    const int level = levelAt(mv);
    ASSERT_GE(level, previous) << mv << " mV";
    previous = level;
  }
  EXPECT_EQ(previous, 100);
}

TEST_F(BatteryLevelTest, MedianIgnoresOneHighAndOneLowOutlier) {
  EXPECT_EQ(levelOf({3000, 3745, 3740, 4100, 3742}), levelAt(3742));
  EXPECT_EQ(levelOf({3000, 3745, 3740, 4100, 3742}), 20);
}

TEST_F(BatteryLevelTest, MedianIgnoresTwoHighOutliers) { EXPECT_EQ(levelOf({4150, 3740, 4190, 3740, 3740}), 20); }

TEST_F(BatteryLevelTest, TakesFiveSamplesPerLevel) {
  levelAt(3740);
  EXPECT_EQ(fake_adc::reads, 5);
}

TEST_F(BatteryLevelTest, AllZeroReadIsUnknownAndLeavesPercentAlone) {
  fake_adc::feed({0, 0, 0, 0, 0});
  uint8_t percent = UNCHANGED;
  EXPECT_FALSE(power.readBatteryLevel(percent));
  EXPECT_EQ(percent, UNCHANGED);
}

TEST_F(BatteryLevelTest, ThreeZerosOfFiveIsUnknown) { EXPECT_EQ(levelOf({0, 3740, 0, 3740, 0}), -1); }

TEST_F(BatteryLevelTest, OneOrTwoZerosStillGiveALevel) {
  EXPECT_EQ(levelOf({0, 3740, 3740, 3740, 3740}), 20);
  EXPECT_EQ(levelOf({3740, 0, 3740, 0, 3740}), 20);
}

TEST_F(BatteryLevelTest, WorksThroughTheX4Divider) {
  BoardConfig::ACTIVE.batteryDividerMultiplier = 2.0f;  // ADC sees half the battery voltage
  EXPECT_EQ(levelAt(1870), 20);                         // 3740 mV
  EXPECT_EQ(levelAt(1874), 22);                         // 3748 mV
  EXPECT_EQ(levelAt(2100), 100);                        // 4200 mV
}

TEST_F(BatteryLevelTest, PercentageStillUsesTheTenPercentNotch) {
  // First call on the real X4 divider; the monitor inside getBatteryPercentage() keeps it.
  BoardConfig::ACTIVE.batteryDividerMultiplier = 2.0f;
  fake_adc::feed({1874});  // 3748 mV, which is 22% on the fine scale
  EXPECT_EQ(power.getBatteryPercentage(), 20);
}
