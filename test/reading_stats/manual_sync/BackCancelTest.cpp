// How a manual sync sees Back while it blocks the loop task. The buttons are a script on the fake millis() clock.
#include <Arduino.h>
#include <HalGPIO.h>
#include <gtest/gtest.h>

#include "BackCancel.h"
#include "MappedInputManager.h"

namespace {

using Frame = MappedInputManager::Frame;

class BackCancelTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_arduino::ticks = 1000;
    gpio.raw = false;
  }
  MappedInputManager input;
};

TEST_F(BackCancelTest, AShortPressSeenByOnePollStays) {
  input.read = [this] { return Frame{false, input.updates == 1, false}; };
  BackCancel back(input);

  EXPECT_TRUE(BackCancel::stop(&back));
  fake_arduino::ticks += 100;
  EXPECT_TRUE(back.requested());
  EXPECT_TRUE(input.deferred) << "the main loop still acts on Home";
}

TEST_F(BackCancelTest, PollsTheInputAtMostEveryTenMilliseconds) {
  BackCancel back(input);
  EXPECT_FALSE(back.requested());
  fake_arduino::ticks += 9;
  EXPECT_FALSE(back.requested());
  EXPECT_EQ(input.updates, 1);
  fake_arduino::ticks += 1;
  EXPECT_FALSE(back.requested());
  EXPECT_EQ(input.updates, 2);
}

TEST_F(BackCancelTest, ARawContactGetsASecondSample) {
  gpio.raw = true;
  // Down only once the debounce time has passed.
  input.read = [] { return Frame{fake_arduino::ticks >= 1005, false, false}; };
  BackCancel back(input);

  EXPECT_TRUE(back.requested());
  EXPECT_EQ(input.updates, 2);
}

TEST_F(BackCancelTest, TheHomeGestureCancels) {
  input.read = [] { return Frame{false, false, true}; };
  BackCancel back(input);

  EXPECT_TRUE(back.requested());
}

TEST_F(BackCancelTest, WaitsUntilBackIsReleased) {
  input.read = [] { return Frame{fake_arduino::ticks < 1300, false, false}; };
  BackCancel back(input);
  ASSERT_TRUE(back.requested());

  back.waitForRelease();

  EXPECT_GE(fake_arduino::ticks, 1300u);
  EXPECT_FALSE(input.isPressed(MappedInputManager::Button::Back));
}

TEST_F(BackCancelTest, WaitsAlsoForAPressAfterTheLastPoll) {
  input.read = [] { return Frame{fake_arduino::ticks >= 1100 && fake_arduino::ticks < 1300, false, false}; };
  BackCancel back(input);
  ASSERT_FALSE(back.requested());
  fake_arduino::ticks = 1200;

  back.waitForRelease();

  EXPECT_GE(fake_arduino::ticks, 1300u);
}

}  // namespace
