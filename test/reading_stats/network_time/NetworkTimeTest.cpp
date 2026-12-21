#include <Arduino.h>
#include <TrustedTime.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include "NetworkTime.h"
#include "TimeSource.h"

namespace {

constexpr int64_t TRUE_TIME = 1780000000;
bool stepArmed = false;
unsigned long stepBase = 0;
unsigned long stepDelay = 0;

// The SNTP task answers `ms` after this call; unsigned arithmetic, so it also holds across a clock wrap.
void stepIn(const unsigned long ms) {
  stepArmed = true;
  stepBase = fake_arduino::ticks;
  stepDelay = ms;
}

void sntpTask(const unsigned long ticks) {
  if (stepArmed && ticks - stepBase >= stepDelay) {
    stepArmed = false;  // one answer per stepIn()
    timeSource::recordStep(1760000000, TRUE_TIME);
  }
}

class NetworkTimeTest : public ::testing::Test {
 protected:
  void SetUp() override {
    timeSource::detail::rtc = timeSource::Record{};  // a power loss
    timeSource::begin();
    fake_arduino::ticks = 100000;
    fake_arduino::onDelay = sntpTask;
    fake_sntp::enabled = false;
    fake_sntp::restarts = 0;
    fake::startSyncCalls = 0;
    fake_sntp::onRestart = nullptr;
    stepArmed = false;
  }
  void TearDown() override {
    fake_arduino::onDelay = nullptr;
    fake_sntp::onRestart = nullptr;
  }
};

}  // namespace

TEST_F(NetworkTimeTest, ATrustedPowerOnDoesNotWaitOrTouchSntp) {
  timeSource::recordStep(1760000000, TRUE_TIME);
  fake_sntp::enabled = true;
  const unsigned long before = fake_arduino::ticks;

  EXPECT_FALSE(networkTime::needed());
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::TRUSTED);
  EXPECT_EQ(fake_arduino::ticks, before);
  EXPECT_EQ(fake_sntp::restarts, 0);
  EXPECT_EQ(fake::startSyncCalls, 0);
}

TEST_F(NetworkTimeTest, AStepThatArrivesInTimeEndsTheWait) {
  fake_sntp::enabled = true;
  const unsigned long began = fake_arduino::ticks;
  stepIn(3000);

  EXPECT_TRUE(networkTime::needed());
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::ARRIVED);
  EXPECT_GE(fake_arduino::ticks, began + 3000);
  EXPECT_LT(fake_arduino::ticks, began + 3200);
  EXPECT_TRUE(timeSource::snapshot().hasStep);
}

TEST_F(NetworkTimeTest, SntpIsRestartedBeforeTheWaitBegins) {
  fake_sntp::enabled = true;
  const unsigned long began = fake_arduino::ticks;
  stepIn(1000);
  networkTime::waitForStep();
  EXPECT_EQ(fake_sntp::restarts, 1);
  EXPECT_EQ(fake_sntp::restartTick, began);  // before the first delay
  EXPECT_EQ(fake::startSyncCalls, 0);
}

TEST_F(NetworkTimeTest, SntpThatIsOffIsStartedInsteadOfRestarted) {
  fake_sntp::enabled = false;
  stepIn(1000);
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::ARRIVED);
  EXPECT_EQ(fake::startSyncCalls, 1);
  EXPECT_EQ(fake_sntp::restarts, 0);
}

TEST_F(NetworkTimeTest, NoStepGivesUpAfterTenSeconds) {
  fake_sntp::enabled = true;
  const unsigned long began = fake_arduino::ticks;
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::TIMED_OUT);
  EXPECT_GE(fake_arduino::ticks, began + networkTime::WAIT_MS);
  EXPECT_LT(fake_arduino::ticks, began + networkTime::WAIT_MS + 200);
  EXPECT_FALSE(timeSource::snapshot().hasStep);
}

TEST_F(NetworkTimeTest, AStepRightAtTheLimitStillCountsIfItIsSeenBeforeTheDeadline) {
  fake_sntp::enabled = true;
  stepIn(networkTime::WAIT_MS - 100);
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::ARRIVED);
}

TEST_F(NetworkTimeTest, ADeepSleepWakeInATrustedSpanDoesNotWait) {
  timeSource::recordStep(1760000000, TRUE_TIME);
  timeSource::begin();  // a wake: the RTC record is kept
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::TRUSTED);
}

TEST_F(NetworkTimeTest, ThePollingNeverReadsTheOneShotSntpStatus) {
  fake_sntp::enabled = true;
  fake_sntp::reads = 0;
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::TIMED_OUT);
  EXPECT_EQ(fake_sntp::reads, 0);  // sntp_get_sync_status() resets after one read: lib/TrustedTime owns it
}

TEST_F(NetworkTimeTest, AStepThatLandsInsideTheRestartIsNotLost) {
  fake_sntp::enabled = true;
  fake_sntp::onRestart = [] { timeSource::recordStep(1760000000, TRUE_TIME); };
  const unsigned long began = fake_arduino::ticks;
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::ARRIVED);
  EXPECT_LT(fake_arduino::ticks, began + 200);
}

TEST_F(NetworkTimeTest, TheDeadlineHoldsAcrossAMillisWraparound) {
  fake_sntp::enabled = true;
  fake_arduino::ticks = ~0UL - 2000;
  const unsigned long began = fake_arduino::ticks;
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::TIMED_OUT);
  EXPECT_EQ(fake_arduino::ticks - began >= networkTime::WAIT_MS, true);  // unsigned: the clock wrapped
  EXPECT_LT(fake_arduino::ticks - began, networkTime::WAIT_MS + 200);
}

TEST_F(NetworkTimeTest, AStepAfterAMillisWraparoundStillEndsTheWait) {
  fake_sntp::enabled = true;
  fake_arduino::ticks = ~0UL - 2000;
  stepIn(5000);  // lands after the clock has wrapped
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::ARRIVED);
}

TEST_F(NetworkTimeTest, ANewStepIsAskedForEvenInATrustedSpan) {
  timeSource::recordStep(1760000000, TRUE_TIME);  // weeks ago, before a long deep sleep
  fake_sntp::enabled = true;
  const uint32_t generation = timeSource::snapshot().generation;
  const unsigned long began = fake_arduino::ticks;
  stepIn(2000);

  EXPECT_EQ(networkTime::waitForNewStep(), networkTime::Wait::ARRIVED);
  EXPECT_EQ(fake_sntp::restarts, 1);
  EXPECT_GE(fake_arduino::ticks, began + 2000);
  EXPECT_EQ(timeSource::snapshot().generation, generation + 1);
}

TEST_F(NetworkTimeTest, ANewStepThatNeverComesTimesOutInATrustedSpan) {
  timeSource::recordStep(1760000000, TRUE_TIME);
  fake_sntp::enabled = true;
  const unsigned long began = fake_arduino::ticks;

  EXPECT_EQ(networkTime::waitForNewStep(), networkTime::Wait::TIMED_OUT);
  EXPECT_GE(fake_arduino::ticks, began + networkTime::WAIT_MS);
}

TEST_F(NetworkTimeTest, ANewStepStartsSntpThatIsOff) {
  stepIn(500);
  EXPECT_EQ(networkTime::waitForNewStep(), networkTime::Wait::ARRIVED);
  EXPECT_EQ(fake::startSyncCalls, 1);
}

TEST_F(NetworkTimeTest, RequestRestartsSntpThatIsAlreadyRunning) {
  fake_sntp::enabled = true;
  networkTime::request();
  EXPECT_EQ(fake_sntp::restarts, 1);
  EXPECT_EQ(fake::startSyncCalls, 0);
}

TEST_F(NetworkTimeTest, RequestStartsSntpThatIsOff) {
  fake_sntp::enabled = false;
  networkTime::request();
  EXPECT_EQ(fake::startSyncCalls, 1);
  EXPECT_EQ(fake_sntp::restarts, 0);
}

namespace {
// The first request is lost; the answer comes 300 ms after the second one.
void answerTheSecondRequest() {
  if (fake_sntp::restarts == 2) stepIn(300);
}
}  // namespace

TEST_F(NetworkTimeTest, ALostFirstRequestIsAskedAgainWithinTheWait) {
  fake_sntp::enabled = true;
  fake_sntp::onRestart = answerTheSecondRequest;
  const unsigned long began = fake_arduino::ticks;

  EXPECT_EQ(networkTime::waitForNewStep(), networkTime::Wait::ARRIVED);
  EXPECT_EQ(fake_sntp::restarts, 2);
  EXPECT_GE(fake_arduino::ticks, began + networkTime::RETRY_MS + 300);
  EXPECT_LT(fake_arduino::ticks, began + 5000);
}

TEST_F(NetworkTimeTest, AStepBeforeTheRetryMakesNoSecondRequest) {
  fake_sntp::enabled = true;
  stepIn(networkTime::RETRY_MS - 500);

  EXPECT_EQ(networkTime::waitForNewStep(), networkTime::Wait::ARRIVED);
  EXPECT_EQ(fake_sntp::restarts, 1);
}

TEST_F(NetworkTimeTest, ANewStepThatNeverComesIsAskedTwiceAndStillEndsAtTheLimit) {
  fake_sntp::enabled = true;
  const unsigned long began = fake_arduino::ticks;

  EXPECT_EQ(networkTime::waitForNewStep(), networkTime::Wait::TIMED_OUT);
  EXPECT_EQ(fake_sntp::restarts, 2);
  EXPECT_EQ(fake_sntp::restartTick, began + networkTime::RETRY_MS);
  EXPECT_GE(fake_arduino::ticks, began + networkTime::WAIT_MS);
  EXPECT_LT(fake_arduino::ticks, began + networkTime::WAIT_MS + 200);
}

// The join has just asked: the restart drops that answer, and a server that limits its rate may skip the next one.
TEST_F(NetworkTimeTest, WaitForStepAlsoAsksAgainWhenItsFirstRequestIsLost) {
  fake_sntp::enabled = true;
  fake_sntp::onRestart = answerTheSecondRequest;
  const unsigned long began = fake_arduino::ticks;

  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::ARRIVED);
  EXPECT_EQ(fake_sntp::restarts, 2);
  EXPECT_LT(fake_arduino::ticks, began + 5000);
}

TEST_F(NetworkTimeTest, WaitForStepAsksTwiceAtMost) {
  fake_sntp::enabled = true;
  EXPECT_EQ(networkTime::waitForStep(), networkTime::Wait::TIMED_OUT);
  EXPECT_EQ(fake_sntp::restarts, 2);
}
