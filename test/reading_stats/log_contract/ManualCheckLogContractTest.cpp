// The reader flush while a manual time check is pending, and the session log after the check.
#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "SessionLogReader.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/session/SessionStamp.h"
#include "readingstats/time/ChipRepair.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {

constexpr int64_t FLOOR = 1760000000;   // a raw clock restored from the floor
constexpr int64_t CHIP = 1790000000;    // a plausible clock chip reading
constexpr int64_t MANUAL = 1780000000;  // the time a user sets by hand
constexpr int64_t HOURS3 = 3 * 3600;
const std::string DOC = "0123456789abcdef0123456789abcdef";
const std::string TITLE = "A Book";
const std::string PATH = "/books/a.epub";

void sntpStep(const int64_t before, const int64_t after) {
  fake::rawTime = before;
  timeSource::beginStep();
  fake::now = after;
  fake::rawTime = after;
  timeSource::recordStep(before, after);
}

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  EXPECT_TRUE(reader.open(0));
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session.start);
  std::sort(out.begin(), out.end());
  return out;
}

size_t logLines() {
  const std::string log = fake::contents(SessionLogReader::LOG_PATH);
  return static_cast<size_t>(std::count(log.begin(), log.end(), '\n'));
}

sessionStamp::Facts factsOf(const sessionStamp::Stamp& stamp) {
  sessionStamp::Facts facts;
  facts.start = stamp.epoch;
  facts.fromChip = stamp.fromChip;
  facts.tag = stamp.tag;
  facts.seconds = 60;
  facts.pages = 5;
  facts.startBp = 100;
  facts.endBp = 200;
  facts.logDocument = &DOC;
  facts.pluginDocument = &DOC;
  facts.title = &TITLE;
  facts.path = &PATH;
  return facts;
}

heldSessions::Held onlyHeld() {
  heldSessions::Held out;
  size_t seen = 0;
  struct Visit {
    heldSessions::Held* out;
    size_t* seen;
  } visit{&out, &seen};
  heldSessions::forEach(
      [](void* context, const heldSessions::Held& held) {
        const Visit& v = *static_cast<Visit*>(context);
        *v.out = held;
        ++*v.seen;
        return true;
      },
      &visit);
  EXPECT_EQ(seen, 1u);
  return out;
}

class ManualCheckLogContract : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_nvs::clearKeyed();
    fake::chipNow = 0;
    fake::chipPresent = false;
    fake::chipWrites = 0;
    fake::now = FLOOR;
    fake::rawTime = FLOOR;
    timeSource::recordStep(0, 0);  // ends a step an earlier test left under way
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    manualClock::detail::reset();
    chipRepair::detail::reset();
  }
};

}  // namespace

TEST_F(ManualCheckLogContract, AChipBoardWithAPendingCheckHoldsTheSessionAndAppendsItAfterTheCheck) {
  fake::chipPresent = true;
  fake::chipNow = CHIP;
  fake::rawTime = FLOOR + 1000;
  ASSERT_EQ(manualClock::set(CHIP + HOURS3), manualClock::Set::SET);
  ASSERT_TRUE(manualClock::checkPending());

  fake::chipNow = CHIP + 100;
  const sessionStamp::Stamp stamp = sessionStamp::take();
  ASSERT_FALSE(stamp.fromChip);  // the chip is not a date while a chip-board manual setting exists
  EXPECT_EQ(sessionStamp::flushSession(factsOf(stamp)), sessionStamp::Disposition::HELD);
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());
  EXPECT_EQ(heldSessions::count(), 1u);
  const heldSessions::Held held = onlyHeld();
  EXPECT_EQ(held.manualStart, CHIP + 100 + HOURS3);  // the raw start plus the manual offset
  EXPECT_NE(held.manualGeneration, 0u);

  fake::chipNow = CHIP + 200;
  sntpStep(FLOOR + 1200, CHIP + 200 + HOURS3 + 30);
  const dating::Result result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(logLines(), 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{CHIP + 100 + HOURS3}));

  EXPECT_EQ(dating::dateAndPublish().published, 0u);  // appended once
  EXPECT_EQ(logLines(), 1u);
  EXPECT_TRUE(chipRepair::poll());  // the checked record lets the chip take network time
  EXPECT_EQ(fake::chipWrites, 1);
}

TEST_F(ManualCheckLogContract, ATrustedX4SpanWithAPendingCheckHoldsTheSessionAndAppendsItAfterTheCheck) {
  fake::rawTime = FLOOR + 1000;
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  const int64_t offset = MANUAL - (FLOOR + 1000);
  sntpStep(FLOOR + 2000, FLOOR + 2000 + offset + 30);  // the span is trusted now, the check has not run
  ASSERT_TRUE(manualClock::checkPending());

  fake::rawTime = FLOOR + 2000 + offset + 130;
  const sessionStamp::Stamp stamp = sessionStamp::take();
  ASSERT_TRUE(stamp.tag.trusted);
  ASSERT_FALSE(stamp.fromChip);
  EXPECT_EQ(sessionStamp::flushSession(factsOf(stamp)), sessionStamp::Disposition::HELD);
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());
  EXPECT_EQ(heldSessions::count(), 1u);

  const dating::Result result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(logLines(), 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{stamp.epoch}));
  EXPECT_FALSE(manualClock::checkPending());

  // With the check done, a new session of the trusted span goes straight to the log.
  const sessionStamp::Stamp next = sessionStamp::take();
  EXPECT_EQ(sessionStamp::flushSession(factsOf(next)), sessionStamp::Disposition::APPEND);
}

TEST_F(ManualCheckLogContract, AStartStampedDuringAChipBoardManualSettingIsHeldAfterTheCheckAndKeepsRawPlusDelta) {
  fake::chipPresent = true;
  fake::chipNow = CHIP;
  fake::rawTime = FLOOR + 1000;
  ASSERT_EQ(manualClock::set(CHIP + HOURS3), manualClock::Set::SET);

  const sessionStamp::Stamp stamp = sessionStamp::take();
  ASSERT_FALSE(stamp.fromChip);
  ASSERT_FALSE(stamp.tag.trusted);

  const int64_t before = FLOOR + 1200;
  const int64_t after = CHIP + 200 + HOURS3 + 30;
  fake::chipNow = CHIP + 200;
  sntpStep(before, after);
  EXPECT_TRUE(dating::dateAndPublish().ok);  // the check runs, the record is CHECKED
  EXPECT_TRUE(chipRepair::poll());           // the chip is written
  EXPECT_EQ(fake::chipWrites, 1);
  ASSERT_FALSE(manualClock::checkPending());

  EXPECT_EQ(sessionStamp::flushSession(factsOf(stamp)), sessionStamp::Disposition::HELD);
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());
  EXPECT_EQ(dating::dateAndPublish().published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{stamp.epoch + (after - before)}));
  EXPECT_EQ(dating::dateAndPublish().published, 0u);
  EXPECT_EQ(logLines(), 1u);
}

TEST_F(ManualCheckLogContract, ACheckedChipBoardSettingWhoseChipWriteIsDueIgnoresTheChipAfterAPowerLoss) {
  fake::chipPresent = true;
  fake::chipNow = CHIP;
  fake::rawTime = FLOOR + 1000;
  ASSERT_EQ(manualClock::set(CHIP + HOURS3), manualClock::Set::SET);
  sntpStep(FLOOR + 1200, CHIP + 200 + HOURS3 + 30);
  manualClock::Due due;
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  ASSERT_TRUE(manualClock::chipWriteDue());

  // Power loss before the chip write: the span record is gone, the NVS record stays CHECKED.
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
  manualClock::detail::reset();
  fake::rawTime = FLOOR + 50;
  fake::chipNow = CHIP + 300;
  ASSERT_TRUE(manualClock::chipWriteDue());

  const sessionStamp::Stamp stamp = sessionStamp::take();
  EXPECT_FALSE(stamp.fromChip);
  EXPECT_FALSE(stamp.tag.trusted);
  const timeState::Info info = timeState::now();
  EXPECT_NE(info.state, timeState::State::Trusted);
  EXPECT_NE(info.knownNow, CHIP + 300);
}
