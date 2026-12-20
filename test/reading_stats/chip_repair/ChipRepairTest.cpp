// Network time writes a clock chip that holds no plausible date, once per step generation, from the main loop.
#include <HalClock.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include "ChipRepair.h"
#include "ManualClock.h"
#include "TimeSource.h"
#include "TimeState.h"

namespace {
constexpr int64_t JAN_15_2027_0800_UTC = 1800000000;
constexpr time_t CHIP_UNSET = 946684800;  // an unset chip answers 2000-01-01
constexpr time_t CHIP_SET = 1799990000;   // a plausible date a few hours earlier

void powerLoss() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
}

class ChipRepairTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_random::next = 0xABCD1234;
    fake::now = 0;
    fake::rawTime = 400;
    fake::chipNow = CHIP_UNSET;
    fake::chipPresent = true;
    fake::chipWrites = 0;
    fake::chipWritten = 0;
    fake_nvs::clearKeyed();
    powerLoss();
    manualClock::detail::reset();
    chipRepair::detail::reset();
  }

  // The SNTP override records a step: the system clock now reads `utc`.
  static void sntpStep(int64_t utc) {
    const int64_t before = fake::rawTime;
    fake::now = utc;
    fake::rawTime = utc;
    timeSource::recordStep(before, utc);
  }
};
}  // namespace

TEST_F(ChipRepairTest, UnsetChipIsWrittenWithNetworkTime) {
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 1);
  EXPECT_EQ(fake::chipWritten, JAN_15_2027_0800_UTC);
}

TEST_F(ChipRepairTest, ChipThatAnswersNothingIsWritten) {
  fake::chipNow = 0;
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 1);
}

TEST_F(ChipRepairTest, ChipWithAPlausibleDateIsUntouched) {
  fake::chipNow = CHIP_SET;
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);
  EXPECT_EQ(fake::chipNow, CHIP_SET);
}

TEST_F(ChipRepairTest, NothingIsWrittenBeforeNetworkTime) {
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);
}

TEST_F(ChipRepairTest, NothingIsWrittenMidStep) {
  timeSource::beginStep();  // the SNTP task set the clock but has not recorded the step yet
  fake::rawTime = JAN_15_2027_0800_UTC;
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);
  timeSource::recordStep(400, JAN_15_2027_0800_UTC);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 1);
}

TEST_F(ChipRepairTest, NothingIsWrittenWhileALaterStepIsUnderWay) {
  sntpStep(JAN_15_2027_0800_UTC);  // not polled yet
  timeSource::beginStep();         // a second step set the clock but is not recorded yet
  fake::rawTime = JAN_15_2027_0800_UTC + 60;
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);
  timeSource::recordStep(JAN_15_2027_0800_UTC, JAN_15_2027_0800_UTC + 60);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWritten, JAN_15_2027_0800_UTC + 60);
}

TEST_F(ChipRepairTest, BoardWithoutAChipWritesNothing) {
  fake::chipPresent = false;
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);
}

TEST_F(ChipRepairTest, OneCheckPerGeneration) {
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_TRUE(chipRepair::poll());
  fake::chipNow = CHIP_UNSET;  // the chip lost its date again within the same generation
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 1);
}

TEST_F(ChipRepairTest, ALaterStepChecksAgain) {
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_TRUE(chipRepair::poll());
  fake::chipNow = CHIP_UNSET;
  sntpStep(JAN_15_2027_0800_UTC + 3600);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 2);
  EXPECT_EQ(fake::chipWritten, JAN_15_2027_0800_UTC + 3600);
}

// A chip board whose chip holds a plausible date, with a manual setting waiting for its check.
TEST_F(ChipRepairTest, AnUncheckedManualSettingHoldsTheWriteWithoutConsumingTheGeneration) {
  fake::chipNow = CHIP_SET;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(CHIP_SET + 3 * 3600, generation), manualClock::Set::SET);
  sntpStep(CHIP_SET + 3 * 3600 + 30);
  ASSERT_TRUE(manualClock::checkPending());
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);

  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  EXPECT_TRUE(chipRepair::poll());  // the same generation, now that the check is done
  EXPECT_EQ(fake::chipWrites, 1);
  EXPECT_EQ(fake::chipWritten, CHIP_SET + 3 * 3600 + 30);
  EXPECT_FALSE(manualClock::chipWriteDue());
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 1);
}

TEST_F(ChipRepairTest, ACheckedManualSettingWritesTheChipOnEveryNewGenerationUntilItSucceeds) {
  fake::chipNow = CHIP_SET;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(CHIP_SET + 3 * 3600, generation), manualClock::Set::SET);
  sntpStep(CHIP_SET + 3 * 3600 + 30);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);

  fake::chipPresent = false;  // the write fails
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_TRUE(manualClock::chipWriteDue());
  sntpStep(CHIP_SET + 3 * 3600 + 90);
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_TRUE(manualClock::chipWriteDue());

  fake::chipPresent = true;
  EXPECT_FALSE(chipRepair::poll());  // the generation was handled: it waits for the next one
  sntpStep(CHIP_SET + 3 * 3600 + 150);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 1);
  EXPECT_EQ(fake::chipWritten, CHIP_SET + 3 * 3600 + 150);
  EXPECT_FALSE(manualClock::chipWriteDue());
}

TEST_F(ChipRepairTest, APlausibleChipWithoutAManualRecordIsStillNeverWritten) {
  fake::chipNow = CHIP_SET;
  sntpStep(JAN_15_2027_0800_UTC);
  EXPECT_FALSE(chipRepair::poll());
  sntpStep(JAN_15_2027_0800_UTC + 60);
  EXPECT_FALSE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 0);
}

TEST_F(ChipRepairTest, APowerCutAfterTheChipWriteNeverAppliesTheOffsetTwiceAndTheNextArrivalWritesAgain) {
  fake::chipNow = CHIP_SET;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(CHIP_SET + 3 * 3600, generation), manualClock::Set::SET);
  sntpStep(CHIP_SET + 3 * 3600 + 30);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);

  // chipRepair wrote the chip, then the power went before chipWritten().
  ASSERT_TRUE(halClock.setUtc(static_cast<time_t>(due.networkNow)));
  powerLoss();
  manualClock::detail::reset();
  chipRepair::detail::reset();

  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(timeState::now().manual);
  EXPECT_FALSE(manualClock::checkPending());
  EXPECT_TRUE(manualClock::chipWriteDue());

  sntpStep(CHIP_SET + 3 * 3600 + 400);
  EXPECT_TRUE(chipRepair::poll());
  EXPECT_EQ(fake::chipWrites, 2);
  EXPECT_FALSE(manualClock::chipWriteDue());
  EXPECT_FALSE(fake_nvs::keyed().count("rec"));
}
