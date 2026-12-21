#include <Arduino.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#include "ManualClock.h"
#include "PageSidecar.h"
#include "SessionLogReader.h"
#include "UploadDating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/TimeSource.h"

using heldSessions::Held;

namespace {

constexpr int64_t FLOOR = 1760000000;
constexpr int64_t TRUE0 = 1780000000;
constexpr int64_t DELTA = TRUE0 - FLOOR;
constexpr int64_t MANUAL = 1775000000;  // the time a user sets by hand

std::vector<dating::Notice> notices;

void onNotice(void*, const dating::Notice notice) { notices.push_back(notice); }

size_t loggedCount() {
  SessionLogReader reader;
  if (!reader.open(0)) return 0;
  SessionLogReader::Session session;
  size_t n = 0;
  while (reader.next(session)) ++n;
  return n;
}

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  if (!reader.open(0)) return out;
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session.start);
  std::sort(out.begin(), out.end());
  return out;
}

Held make(const int64_t raw, const uint32_t span, const uint32_t generation = 0) {
  Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = generation;
  held.rawEnd = raw + 60;
  held.seconds = 60;
  held.pages = 5;
  held.startBp = 10;
  held.endBp = 20;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book");
  snprintf(held.path, sizeof(held.path), "/books/a.epub");
  return held;
}

void hold(const int64_t raw, const uint32_t span, const uint32_t generation = 0) {
  ASSERT_EQ(heldSessions::append(make(raw, span, generation)), heldSessions::Added::ADDED);
}

// The SNTP task answers this many ms after the test arms it.
bool stepArmed = false;
unsigned long stepBase = 0;
unsigned long stepDelay = 0;
void stepIn(const unsigned long ms) {
  stepArmed = true;
  stepBase = fake_arduino::ticks;
  stepDelay = ms;
}
void sntpTask(const unsigned long ticks) {
  if (stepArmed && ticks - stepBase >= stepDelay && !timeSource::snapshot().hasStep) {
    timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  }
}

uint16_t announcedEvents = 0;
void countAnnounced(const heldSessions::Held&, int64_t) { ++announcedEvents; }

// A step 2 s after the test arms it, taken against the manual clock instead of the fixed one.
unsigned long manualStepAt = 0;
int64_t manualStepOffset = 0;
void manualSntpTask(const unsigned long ticks) {
  if (ticks - manualStepAt >= 2000 && !timeSource::snapshot().hasStep) {
    timeSource::recordStep(FLOOR + 2000, FLOOR + 2000 + manualStepOffset);
  }
}

class UploadDatingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    timeSource::detail::pending = timeSource::PendingRecord{};  // begin() clears it only with the policy on
    fake::reset();
    fake::resetCut();
    fake::keepsClock = false;
    fake_nvs::storedSpan = 0;
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    manualClock::detail::reset();
    span = timeSource::snapshot().span;
    dating::detail::resetBackground();
    notices.clear();
    stepArmed = false;
    fake_arduino::ticks = 100000;
    fake_arduino::onDelay = sntpTask;
    fake_sntp::enabled = true;
    fake_sntp::restarts = 0;
    fake::startSyncCalls = 0;
  }
  void TearDown() override {
    fake::keepsClock = false;
    fake_arduino::onDelay = nullptr;
    dating::setPublished(nullptr);  // a failed ASSERT must not leave a test's hook for the next one
  }
  uint32_t span = 0;
};

}  // namespace

TEST_F(UploadDatingTest, NothingHeldNeitherWaitsNorTouchesSntp) {
  const unsigned long before = fake_arduino::ticks;
  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::NOTHING_HELD);
  EXPECT_FALSE(up.waited);
  EXPECT_EQ(fake_arduino::ticks, before);
  EXPECT_EQ(fake_sntp::restarts, 0);
  EXPECT_TRUE(notices.empty());
}

TEST_F(UploadDatingTest, AStepThatArrivesInTimeDatesAndAppendsBeforeItReturns) {
  hold(FLOOR + 100, span);
  hold(FLOOR + 300, span);
  stepIn(2000);

  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::DATED);
  EXPECT_TRUE(up.waited);
  EXPECT_EQ(up.result.published, 2u);
  EXPECT_EQ(fake_sntp::restarts, 1);  // SNTP was restarted before the wait
  EXPECT_EQ(notices, (std::vector<dating::Notice>{dating::Notice::GETTING_TIME, dating::Notice::READY}));
  // What the upload reads is already there: the log holds both sessions, none left held.
  EXPECT_EQ(loggedCount(), 2u);
  EXPECT_EQ(heldSessions::count(), 0u);
  uint16_t pages = 0;
  EXPECT_TRUE(PageSidecar::find(FLOOR + 100 + DELTA, pages));
}

// ClockSyncActivity "Sync clock now" without a chip: wait for the step, then date and announce.
TEST_F(UploadDatingTest, TheClockSyncPathWaitsForTheStepThenDatesAndAnnounces) {
  announcedEvents = 0;
  dating::setPublished(countAnnounced);
  hold(FLOOR + 100, span);
  hold(FLOOR + 300, span);
  stepIn(2000);

  EXPECT_NE(networkTime::waitForNewStep(), networkTime::Wait::TIMED_OUT);
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.announced, 2u);  // under MAX_ANNOUNCED_PER_CALL
  EXPECT_EQ(announcedEvents, 2u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, FLOOR + 300 + DELTA}));
  EXPECT_EQ(heldSessions::count(), 0u);
  dating::setPublished(nullptr);
}

TEST_F(UploadDatingTest, AManualSetIsCheckedOnTheUploadPathBeforeItsSessionsAreLogged) {
  hold(FLOOR + 100, span);
  hold(FLOOR + 300, span);
  fake::rawTime = FLOOR + 1000;
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  const int64_t offset = MANUAL - (FLOOR + 1000);

  // No network time yet: the check is pending, so nothing is logged.
  auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::TIMED_OUT);
  EXPECT_EQ(loggedCount(), 0u);
  EXPECT_EQ(heldSessions::count(), 2u);

  // A step 300 s off the manual clock arrives during the next wait.
  manualStepAt = fake_arduino::ticks;
  fake_arduino::onDelay = manualSntpTask;
  manualStepOffset = offset + 300;
  up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::DATED);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + offset, FLOOR + 300 + offset}));
  EXPECT_EQ(heldSessions::count(), 0u);

  manualClock::CheckResult last{};
  ASSERT_TRUE(manualClock::lastCheck(last));
  EXPECT_EQ(last.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(last.diff, 300);
}

TEST_F(UploadDatingTest, NoNetworkTimeLeavesTheSessionsHeldAndOutOfTheLog) {
  hold(FLOOR + 100, span);
  const unsigned long began = fake_arduino::ticks;

  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::TIMED_OUT);
  EXPECT_TRUE(up.result.waiting);
  EXPECT_EQ(up.result.held, 1u);
  EXPECT_GE(fake_arduino::ticks, began + networkTime::WAIT_MS);
  EXPECT_EQ(notices, (std::vector<dating::Notice>{dating::Notice::GETTING_TIME, dating::Notice::TIMED_OUT}));
  EXPECT_EQ(loggedCount(), 0u);  // an upload now has none of them to send
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(UploadDatingTest, ATrustedPowerOnDatesAtOnceWithoutWaitOrRestart) {
  hold(FLOOR + 100, span);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  const unsigned long before = fake_arduino::ticks;

  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::DATED);
  EXPECT_FALSE(up.waited);
  EXPECT_EQ(fake_arduino::ticks, before);
  EXPECT_EQ(fake_sntp::restarts, 0);
  EXPECT_EQ(fake::startSyncCalls, 0);
  EXPECT_TRUE(notices.empty());
  EXPECT_EQ(loggedCount(), 1u);
}

TEST_F(UploadDatingTest, TheSleepPathPassesNoNoticeAndStillWaits) {
  hold(FLOOR + 100, span);
  stepIn(1000);
  const auto up = dating::dateBeforeUpload();
  EXPECT_EQ(up.prepared, dating::Prepared::DATED);
  EXPECT_EQ(loggedCount(), 1u);
}

TEST_F(UploadDatingTest, TheBackgroundPassDoesNothingWithoutAStep) {
  hold(FLOOR + 100, span);
  dating::pollBackground(1000);
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_EQ(fake_arduino::ticks, 100000u);  // it never waits
}

TEST_F(UploadDatingTest, TheBackgroundPassDatesOnceWhenAStepArrivesOnAnyConnection) {
  hold(FLOOR + 100, span);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  dating::pollBackground(1000);
  EXPECT_EQ(loggedCount(), 1u);
  EXPECT_EQ(heldSessions::count(), 0u);

  // The generation is handled: a session held later waits for a new step or a request.
  hold(FLOOR + 900, span);
  dating::pollBackground(2000);
  EXPECT_EQ(heldSessions::count(), 1u);

  timeSource::recordStep(FLOOR + 1000, TRUE0 + 1000);  // another step: the generation moved
  dating::pollBackground(3000);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(UploadDatingTest, TheWifiScreenRequestDatesWhatIsHeldInATrustedSpan) {
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  dating::pollBackground(1000);  // the boot pass: nothing held
  hold(FLOOR + 900, span);
  dating::pollBackground(2000);
  EXPECT_EQ(heldSessions::count(), 1u);

  dating::requestBackground();
  dating::pollBackground(3000);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedCount(), 1u);
}

TEST_F(UploadDatingTest, ARequestWaitsForTheStepAndThenDates) {
  hold(FLOOR + 100, span);
  dating::requestBackground();
  dating::pollBackground(1000);
  EXPECT_EQ(heldSessions::count(), 1u);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  dating::pollBackground(2000);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(UploadDatingTest, AFailedBackgroundPassRetriesOnlyAfterTheBackoff) {
  hold(FLOOR + 100, span);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  fake::failLogWrites = 1000;
  dating::pollBackground(1000);
  EXPECT_EQ(loggedCount(), 0u);
  EXPECT_EQ(heldSessions::count(), 1u);

  fake::failLogWrites = 0;
  dating::pollBackground(1000 + dating::BACKGROUND_RETRY_MS - 1);
  EXPECT_EQ(heldSessions::count(), 1u);  // still backing off
  dating::pollBackground(1000 + dating::BACKGROUND_RETRY_MS);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedCount(), 1u);
}

TEST_F(UploadDatingTest, TheBackoffHoldsAcrossAMillisWraparound) {
  hold(FLOOR + 100, span);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  fake::failLogWrites = 1000;
  const uint32_t failedAt = UINT32_MAX - 10;
  dating::pollBackground(failedAt);
  ASSERT_EQ(heldSessions::count(), 1u);

  fake::failLogWrites = 0;
  dating::pollBackground(failedAt + 5);  // before the wrap, while the retry time is already past it
  EXPECT_EQ(heldSessions::count(), 1u);
  dating::pollBackground(failedAt + dating::BACKGROUND_RETRY_MS - 1);  // wraps past zero, still too early
  EXPECT_EQ(heldSessions::count(), 1u);
  dating::pollBackground(failedAt + dating::BACKGROUND_RETRY_MS);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(UploadDatingTest, ARequestMadeDuringAFailedPassStaysUntilAPassSucceeds) {
  hold(FLOOR + 100, span);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  dating::pollBackground(1000);  // handles this generation: nothing left held
  hold(FLOOR + 900, span);
  dating::requestBackground();
  fake::failLogWrites = 1000;
  dating::pollBackground(2000);
  ASSERT_EQ(heldSessions::count(), 1u);

  fake::failLogWrites = 0;
  dating::pollBackground(2000 + dating::BACKGROUND_RETRY_MS);
  EXPECT_EQ(heldSessions::count(), 0u);
  hold(FLOOR + 1200, span);  // the request is spent: no more passes for this generation
  dating::pollBackground(2000 + 3 * dating::BACKGROUND_RETRY_MS);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(UploadDatingTest, TheTimedOutNoticeIsNotFollowedByReady) {
  hold(FLOOR + 100, span);
  dating::dateBeforeUpload(onNotice, nullptr);
  ASSERT_EQ(notices.size(), 2u);
  EXPECT_EQ(notices.back(), dating::Notice::TIMED_OUT);
}

TEST_F(UploadDatingTest, ABackgroundPassDatesOneBatchAndCarriesOnWithoutBackoff) {
  const size_t total = 2 * heldSessions::MAX_BATCH + 5;
  for (size_t i = 0; i < total; ++i) hold(FLOOR + 100 + static_cast<int64_t>(i) * 100, span);
  timeSource::recordStep(FLOOR + 50, TRUE0 + 50);
  dating::pollBackground(1000);
  EXPECT_EQ(heldSessions::count(), total - heldSessions::MAX_BATCH);  // one batch per loop pass

  dating::pollBackground(1001);  // the next loop carries on at once, no 30 s wait
  EXPECT_EQ(heldSessions::count(), 5u);
  dating::pollBackground(1002);
  EXPECT_EQ(heldSessions::count(), 0u);
  dating::pollBackground(1003);  // handled: nothing more to do
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(UploadDatingTest, TheEventBudgetIsOneForTheWholeBackgroundBacklog) {
  announcedEvents = 0;
  dating::setPublished(countAnnounced);
  const size_t total = 4 * heldSessions::MAX_BATCH;
  for (size_t i = 0; i < total; ++i) hold(FLOOR + 100 + static_cast<int64_t>(i) * 100, span);
  timeSource::recordStep(FLOOR + 50, TRUE0 + 50);

  EXPECT_EQ(dating::pollBackground(1000), dating::MAX_ANNOUNCED_PER_CALL);
  EXPECT_EQ(dating::pollBackground(1001), 0u);  // the rest of the backlog queues no more events
  dating::pollBackground(1002);
  dating::pollBackground(1003);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(announcedEvents, dating::MAX_ANNOUNCED_PER_CALL);
  dating::setPublished(nullptr);
}

TEST_F(UploadDatingTest, TheSyncPathsStillDateTheWholeBacklogInOneCall) {
  const size_t total = 3 * heldSessions::MAX_BATCH + 1;
  for (size_t i = 0; i < total; ++i) hold(FLOOR + 100 + static_cast<int64_t>(i) * 100, span);
  timeSource::recordStep(FLOOR + 50, TRUE0 + 50);
  EXPECT_EQ(dating::dateBeforeUpload().result.published, total);
  EXPECT_EQ(heldSessions::count(), 0u);
}

// The clock keeps running in sleep (clockPolicy::keepsClock): a sync is trusted for 6 h, and a session after it waits
// for the next sync to be dated.
namespace {
constexpr int64_t H = 3600;
constexpr int64_t SYNC = TRUE0 + 500;  // network time of the first sync

// The SNTP task answers once with this step, `policyDelayMs` after the test arms it.
bool policyArmed = false;
unsigned long policyBase = 0;
unsigned long policyDelayMs = 0;
int64_t policyBefore = 0;
int64_t policyAfter = 0;
void policyTask(const unsigned long ticks) {
  if (!policyArmed || ticks - policyBase < policyDelayMs) return;
  policyArmed = false;
  timeSource::recordStep(policyBefore, policyAfter);
  fake::rawTime = policyAfter;
}
void armStep(const unsigned long delayMs, const int64_t before, const int64_t after) {
  policyArmed = true;
  policyBase = fake_arduino::ticks;
  policyDelayMs = delayMs;
  policyBefore = before;
  policyAfter = after;
  fake_arduino::onDelay = policyTask;
}

size_t queuedCorrections() {
  timeSource::Correction items[timeSource::MAX_PENDING];
  return timeSource::pendingCorrections(items);
}

// Leaves a correction in the queue without a new step: a dating run would save it, one that does not run leaves it. Its
// generation is one no real step uses.
void queueMarker() {
  const timeSource::Record saved = timeSource::detail::rtc;
  timeSource::recordStep(1, 2);
  timeSource::detail::rtc = saved;
  timeSource::detail::pending.items[timeSource::detail::pending.count - 1].generation = 99;
}

class PolicyOnUploadDatingTest : public UploadDatingTest {
 protected:
  void SetUp() override {
    UploadDatingTest::SetUp();
    fake::keepsClock = true;
    policyArmed = false;
  }
  // The first sync, then `elapsed` seconds on the raw clock.
  static void syncedThenWait(const int64_t elapsed) {
    timeSource::recordStep(FLOOR + 500, SYNC);
    fake::rawTime = SYNC + elapsed;
  }
};
}  // namespace

TEST_F(PolicyOnUploadDatingTest, AStaleSyncWaitsForANewStepAndDatesWithTheSharedCorrection) {
  syncedThenWait(7 * H);
  hold(SYNC + H, span, 1);
  // The step lands 2 s into the wait: the clock was 35 min slow after 7 h, 300 s for each hour.
  armStep(2000, SYNC + 7 * H, SYNC + 7 * H + 2100);

  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::DATED);
  EXPECT_TRUE(up.waited);
  EXPECT_EQ(fake_sntp::restarts, 1);
  EXPECT_EQ(notices, (std::vector<dating::Notice>{dating::Notice::GETTING_TIME, dating::Notice::READY}));
  EXPECT_EQ(up.result.published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{SYNC + H + 300}));
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(PolicyOnUploadDatingTest, AStaleSyncWithNoStepInTimeLeavesTheSessionHeldAndNothingLogged) {
  syncedThenWait(7 * H);
  hold(SYNC + H, span, 1);

  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::TIMED_OUT);
  EXPECT_TRUE(up.result.waiting);
  EXPECT_EQ(up.result.held, 1u);
  EXPECT_EQ(notices, (std::vector<dating::Notice>{dating::Notice::GETTING_TIME, dating::Notice::TIMED_OUT}));
  EXPECT_EQ(loggedCount(), 0u);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(PolicyOnUploadDatingTest, AFreshSyncDoesNotWaitAndTheSessionAfterItStaysHeld) {
  syncedThenWait(5 * H);
  hold(SYNC + H, span, 1);
  const unsigned long before = fake_arduino::ticks;

  const auto up = dating::dateBeforeUpload(onNotice, nullptr);
  EXPECT_EQ(up.prepared, dating::Prepared::DATED);
  EXPECT_FALSE(up.waited);
  EXPECT_EQ(fake_arduino::ticks, before);
  EXPECT_EQ(fake_sntp::restarts, 0);
  EXPECT_EQ(fake::startSyncCalls, 0);
  EXPECT_TRUE(notices.empty());
  EXPECT_EQ(up.result.published, 0u);  // no sync after it yet
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(PolicyOnUploadDatingTest, TheBackgroundPassIsDoneOnceADriftingSessionWaitsAndANewStepDatesIt) {
  syncedThenWait(7 * H);
  hold(SYNC + H, span, 1);
  dating::pollBackground(1000);  // the pass finishes: only a new step can date the session
  EXPECT_EQ(heldSessions::count(), 1u);

  // A session a pass would date, held with no request: no later poll reads the held file again.
  hold(FLOOR + 100, span, 0);
  dating::pollBackground(1000 + 31000);
  dating::pollBackground(1000 + 600000);
  EXPECT_EQ(heldSessions::count(), 2u);
  EXPECT_EQ(loggedCount(), 0u);

  timeSource::recordStep(SYNC + 7 * H, SYNC + 7 * H + 2100);
  fake::rawTime = SYNC + 7 * H + 2100;
  dating::pollBackground(1000 + 600001);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, SYNC + H + 300}));
}

TEST_F(PolicyOnUploadDatingTest, APendingManualSettingIsNotRetriedEvery30SecondsAndIsCheckedAfterANewStep) {
  syncedThenWait(6 * H);  // the sync is no longer trusted: a manual set is accepted
  hold(SYNC + H, span, 1);
  const int64_t rawNow = SYNC + 6 * H;
  ASSERT_EQ(manualClock::set(rawNow + 1200), manualClock::Set::SET);

  dating::pollBackground(1000);  // the check waits for a step: nothing to retry before one
  EXPECT_EQ(heldSessions::count(), 1u);
  queueMarker();
  ASSERT_EQ(queuedCorrections(), 1u);
  dating::pollBackground(1000 + 31000);
  dating::pollBackground(1000 + 600000);
  EXPECT_EQ(queuedCorrections(), 1u);  // a pass that ran would have saved it
  EXPECT_EQ(heldSessions::count(), 1u);

  // The first step after the set, 300 s off the manual clock, runs the check and dates the session.
  timeSource::recordStep(rawNow, rawNow + 1500);
  fake::rawTime = rawNow + 1500;
  dating::pollBackground(1000 + 600001);
  EXPECT_EQ(queuedCorrections(), 0u);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{SYNC + H + 250}));
  manualClock::CheckResult last{};
  ASSERT_TRUE(manualClock::lastCheck(last));
  EXPECT_EQ(last.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(last.diff, 300);
}
