#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "Dating.h"
#include "PageSidecar.h"
#include "SessionLogReader.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"

using heldSessions::Held;

namespace {

constexpr int64_t FLOOR = 1760000000;  // where the raw clock starts after a power-on with a restored floor
constexpr int64_t TRUE0 = 1780000000;  // network time the step lands on
constexpr int64_t DELTA = TRUE0 - FLOOR;
constexpr int64_t MANUAL = 1775000000;  // the time a user sets by hand, before TRUE0
constexpr int64_t CHIP = 1774990000;    // a plausible clock chip reading

Held make(const int64_t raw, const uint32_t span, const uint32_t generation = 0, const uint32_t seconds = 60,
          const uint16_t pages = 5) {
  Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = generation;
  held.rawEnd = raw + seconds;
  held.seconds = seconds;
  held.pages = pages;
  held.startBp = 10;
  held.endBp = 20;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book %u", span);
  snprintf(held.path, sizeof(held.path), "/books/%u.epub", span);
  return held;
}

void hold(const Held& held) { ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED); }

// A power loss: the RTC record is gone and the next span id comes from the NVS counter.
uint32_t powerOn() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
  return timeSource::snapshot().span;
}

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  EXPECT_TRUE(reader.open(0));
  SessionLogReader::Session session;
  while (reader.next(session)) {
    EXPECT_FALSE(session.fromChip);  // held sessions never carry clk
    out.push_back(session.start);
  }
  std::sort(out.begin(), out.end());
  return out;
}

// The SNTP override records a step: the system clock moves from `before` to `after`.
void sntpStep(const int64_t before, const int64_t after) {
  fake::rawTime = before;
  timeSource::beginStep();
  fake::now = after;
  fake::rawTime = after;
  timeSource::recordStep(before, after);
}

size_t sidecarRecords() {
  const size_t bytes = fake::contents(PageSidecar::PATH).size();
  return bytes == 0 ? 0 : (bytes - 1) / PageSidecar::RECORD_SIZE;
}

class DatingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    timeSource::detail::pending = timeSource::PendingRecord{};  // begin() clears it only with the policy on
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::chipNow = 0;
    fake::keepsClock = false;
    fake::rawTime = FLOOR + 1000;
    span = powerOn();
    manualClock::detail::reset();
    dating::setPublished(nullptr);
  }
  void TearDown() override { fake::keepsClock = false; }
  uint32_t span = 0;
};

}  // namespace

TEST_F(DatingTest, ANormalSleepShiftsEverySessionByTheStep) {
  hold(make(FLOOR + 100, span));
  hold(make(FLOOR + 300, span, 0, 120, 9));
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_FALSE(result.waiting);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(result.held, 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, FLOOR + 300 + DELTA}));
  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(FLOOR + 300 + DELTA, pages));
  EXPECT_EQ(pages, 9);
}

TEST_F(DatingTest, DaysAwakeKeepTheGapsBetweenSessions) {
  const int64_t day = 86400;
  hold(make(FLOOR + 100, span));
  hold(make(FLOOR + 2 * day, span));
  hold(make(FLOOR + 3 * day + 5000, span));
  timeSource::recordStep(FLOOR + 4 * day, TRUE0 + 4 * day + 1234);  // the raw clock drifted 1234 s

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  const int64_t delta = DELTA + 1234;
  EXPECT_EQ(loggedStarts(),
            (std::vector<int64_t>{FLOOR + 100 + delta, FLOOR + 2 * day + delta, FLOOR + 3 * day + 5000 + delta}));
}

TEST_F(DatingTest, OnePowerLossCountsTheEarlierSpanBackFromTheCurrentOne) {
  const uint32_t before = span;
  span = powerOn();
  ASSERT_NE(span, before);
  hold(make(FLOOR + 100, before));
  hold(make(FLOOR + 300, before));
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  // The current span's first session starts at TRUE0 + 50. The earlier span (raw 100..360, 260 s) ends there.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 + 50 - 260, TRUE0 + 50 - 60, TRUE0 + 50}));
}

TEST_F(DatingTest, TwoPowerLossesLayTheSpansEndToEndInSpanOrder) {
  const uint32_t first = span;
  const uint32_t second = powerOn();
  span = powerOn();
  ASSERT_LT(first, second);
  ASSERT_LT(second, span);
  // The file holds them oldest first; each span's raw clock started over from the same floor.
  hold(make(FLOOR + 100, first));
  hold(make(FLOOR + 100, second));
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 - 70, TRUE0 - 10, TRUE0 + 50}));
}

TEST_F(DatingTest, TheAnchorIsTheStepWhenTheCurrentSpanHoldsNothingEarlier) {
  const uint32_t before = span;
  span = powerOn();
  hold(make(FLOOR + 100, before));  // 60 s long
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 + 200 - 60}));
}

TEST_F(DatingTest, DeepSleepKeepsTheSpanAndAPowerLossStartsANewOne) {
  const uint32_t awake = timeSource::snapshot().span;
  timeSource::begin();  // a deep-sleep wake: the RTC record survives
  EXPECT_EQ(timeSource::snapshot().span, awake);
  hold(make(FLOOR + 100, awake));  // stamped before any step

  const uint32_t afterLoss = powerOn();
  EXPECT_NE(afterLoss, awake);
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 1u);
  // The span of the lost power-on is counted back, not shifted by the new power-on's step.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 + 200 - 60}));
}

TEST_F(DatingTest, NeverSyncedDatesAndPublishesNothing) {
  hold(make(100, span));  // raw time near 0: never synced
  hold(make(400, span));
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_TRUE(result.waiting);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(result.held, 2u);
  EXPECT_FALSE(Storage.exists(PageSidecar::PATH));
  EXPECT_FALSE(Storage.exists("/.crosspoint/reading_sessions.jsonl"));
}

TEST_F(DatingTest, ASyncThatTimedOutLeavesTheSessionsHeldUntilTheStepArrives) {
  hold(make(FLOOR + 100, span));
  EXPECT_TRUE(dating::dateAndPublish().waiting);  // no answer within the wait
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_FALSE(Storage.exists("/.crosspoint/reading_sessions.jsonl"));

  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);  // it arrives later
  const auto result = dating::dateAndPublish();
  EXPECT_FALSE(result.waiting);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA}));
}

TEST_F(DatingTest, ASessionOpenWhenTheStepLandsIsShiftedNotAppendedRaw) {
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  // Started at raw FLOOR + 450 (generation 0), flushed after the step.
  hold(make(FLOOR + 450, span, 0, 100));
  // Started after the step: its raw stamp is network time.
  hold(make(TRUE0 + 600, span, 1));

  EXPECT_EQ(dating::dateAndPublish().published, 2u);
  const auto starts = loggedStarts();
  EXPECT_EQ(starts, (std::vector<int64_t>{TRUE0 + 450, TRUE0 + 600}));
  EXPECT_EQ(std::count(starts.begin(), starts.end(), FLOOR + 450), 0);
}

TEST_F(DatingTest, ASessionStampedAfterAStepInAnEarlierSpanKeepsItsRawStart) {
  const uint32_t before = span;
  span = powerOn();
  hold(make(TRUE0 - 1000, before, 1));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);
  EXPECT_EQ(dating::dateAndPublish().published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 - 1000}));
}

TEST_F(DatingTest, ARepeatedCallChangesNothing) {
  hold(make(FLOOR + 100, span));
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  ASSERT_EQ(dating::dateAndPublish().published, 1u);
  const std::string log = fake::contents("/.crosspoint/reading_sessions.jsonl");
  const std::string sidecar = fake::contents(PageSidecar::PATH);

  const auto again = dating::dateAndPublish();
  EXPECT_TRUE(again.ok);
  EXPECT_EQ(again.published, 0u);
  EXPECT_EQ(fake::contents("/.crosspoint/reading_sessions.jsonl"), log);
  EXPECT_EQ(fake::contents(PageSidecar::PATH), sidecar);
}

TEST_F(DatingTest, ASecondStepInTheSameSpanShiftsNoSessionTwice) {
  hold(make(FLOOR + 100, span));
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  ASSERT_EQ(dating::dateAndPublish().published, 1u);
  const std::string log = fake::contents("/.crosspoint/reading_sessions.jsonl");

  timeSource::recordStep(TRUE0 + 900, TRUE0 + 950);  // a second step: drift
  ASSERT_EQ(timeSource::snapshot().generation, 2u);
  EXPECT_EQ(timeSource::snapshot().step.before, FLOOR + 500);  // the first step is kept
  hold(make(TRUE0 + 1000, span, 2));
  EXPECT_EQ(dating::dateAndPublish().published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, TRUE0 + 1000}));
  EXPECT_EQ(fake::contents("/.crosspoint/reading_sessions.jsonl").compare(0, log.size(), log), 0);  // only appended
}

TEST_F(DatingTest, AFinalManualStartIsCommittedWithItsManualDate) {
  Held held = make(FLOOR + 100, span);
  held.manualStart = FLOOR + 100 + 7777;
  held.manualGeneration = 0;  // checked
  hold(held);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(result.held, 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + 7777}));
}

TEST_F(DatingTest, AnUncheckedManualStartOfAnEndedSpanKeepsItsDateAndCommitsAtTheNextNetworkTime) {
  const uint32_t ended = span;
  span = powerOn();  // the power loss that took the manual clock
  Held held = make(FLOOR + 100, ended);
  held.manualStart = MANUAL;
  held.manualGeneration = 5;  // no live record carries this generation
  hold(held);
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(result.held, 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{MANUAL, TRUE0 + 50}));
}

TEST_F(DatingTest, AManualStartIsMadeUniqueLikeTheOthers) {
  Held first = make(FLOOR + 100, span);
  first.manualStart = MANUAL;
  Held second = make(FLOOR + 300, span);
  second.manualStart = MANUAL;
  hold(first);
  hold(second);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  EXPECT_EQ(dating::dateAndPublish().published, 2u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{MANUAL, MANUAL + 1}));
}

TEST_F(DatingTest, AManualStartLaterThanTheStepInTheCurrentSpanIsDatedByTheStep) {
  Held late = make(FLOOR + 100, span);
  late.manualStart = TRUE0 + 500 + 9999;  // after the network time of the step
  late.manualGeneration = 4;
  Held good = make(FLOOR + 300, span);
  good.manualStart = TRUE0 + 300;
  good.manualGeneration = 4;
  hold(late);
  hold(good);
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  EXPECT_EQ(dating::dateAndPublish().published, 2u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, TRUE0 + 300}));
}

TEST_F(DatingTest, AnEarlierSpanManualStartLaterThanTheNextSpansFirstStartIsCountedBackWithItsSpan) {
  const uint32_t earlier = span;
  span = powerOn();
  Held late = make(FLOOR + 100, earlier);
  late.manualStart = TRUE0 + 1000;  // later than the current span's first start
  late.manualGeneration = 4;
  hold(late);
  hold(make(FLOOR + 300, earlier));  // no manual start: the span's raw gaps stay
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  // The earlier span (raw 100..360) ends where the current span starts (TRUE0 + 50).
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 + 50 - 260, TRUE0 + 50 - 60, TRUE0 + 50}));
}

TEST_F(DatingTest, AManualStartLaterThanALaterSpansManualStartIsCountedBack) {
  const uint32_t first = span;
  const uint32_t second = powerOn();
  span = powerOn();
  Held late = make(FLOOR + 100, first);
  late.manualStart = MANUAL + 5000;  // later than the next span's manual start
  late.manualGeneration = 4;
  Held next = make(FLOOR + 100, second);
  next.manualStart = MANUAL;
  next.manualGeneration = 4;
  hold(late);
  hold(next);
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  // The bad start joins the counted-back group: it ends no later than the later span's manual start.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{MANUAL - 60, MANUAL, TRUE0 + 50}));
}

TEST_F(DatingTest, ACountedBackSlotEndsNoLaterThanALaterSpansManualStart) {
  const uint32_t first = span;
  const uint32_t second = powerOn();
  span = powerOn();
  hold(make(FLOOR + 100, first));  // counted back
  Held manual = make(FLOOR + 100, second);
  manual.manualStart = MANUAL;
  manual.manualGeneration = 4;
  hold(manual);
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  // Without the bound the first span would end at the current span's start, over the second one.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{MANUAL - 60, MANUAL, TRUE0 + 50}));
}

TEST_F(DatingTest, AStartIsMadeUniqueByOneSecond) {
  const uint32_t before = span;
  span = powerOn();
  // The earlier span ends exactly where the current span's first session starts, with a zero-length session.
  hold(make(FLOOR + 100, before, 0, 0));
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);
  EXPECT_EQ(dating::dateAndPublish().published, 2u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 + 50, TRUE0 + 51}));
}

TEST_F(DatingTest, AStartAlreadyInTheSidecarIsAvoided) {
  ASSERT_TRUE(PageSidecar::append(FLOOR + 100 + DELTA, 3));
  hold(make(FLOOR + 100, span, 0, 60, 8));
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);
  EXPECT_EQ(dating::dateAndPublish().published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA + 1}));
  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(FLOOR + 100 + DELTA + 1, pages));
  EXPECT_EQ(pages, 8);
}

TEST_F(DatingTest, ManyEarlierSpansAreFoldedAndStillAllPublishedWithUniqueStarts) {
  std::vector<uint32_t> earlier;
  for (int i = 0; i < 40; ++i) {
    earlier.push_back(span);
    span = powerOn();
  }
  for (const uint32_t id : earlier) hold(make(FLOOR + 100, id));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 40u);
  EXPECT_EQ(result.held, 0u);
  const auto starts = loggedStarts();
  ASSERT_EQ(starts.size(), 40u);
  EXPECT_EQ(std::set<int64_t>(starts.begin(), starts.end()).size(), 40u);
  EXPECT_LE(starts.back(), TRUE0 + 200);
}

TEST_F(DatingTest, MoreThanOneBatchIsPublishedInOneCall) {
  for (int i = 0; i < 70; ++i) hold(make(FLOOR + 100 + i * 100, span));
  timeSource::recordStep(FLOOR + 10000, TRUE0 + 10000);
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 70u);
  EXPECT_EQ(result.held, 0u);
  EXPECT_FALSE(result.more);
  EXPECT_EQ(sidecarRecords(), 70u);
}

TEST_F(DatingTest, AnEarlierSpanThatAlsoHoldsNetworkTimeSessionsEndsBeforeThem) {
  const uint32_t before = span;
  span = powerOn();
  hold(make(FLOOR + 100, before));      // stamped before its power-on's step: raw, counted back
  hold(make(TRUE0 - 5000, before, 1));  // stamped after that step: network time
  hold(make(FLOOR + 50, span));
  timeSource::recordStep(FLOOR + 200, TRUE0 + 200);

  EXPECT_EQ(dating::dateAndPublish().published, 3u);
  // The counted-back session ends at the network-time one instead of at the current span.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 - 5000 - 60, TRUE0 - 5000, TRUE0 + 50}));
}

namespace {

// Runs `setup` (which holds the sessions and records the step), a clean dating run, then the same run cut at
// every mutation, with a deep-sleep wake and a second step before the retry. Every run must end with the
// starts of the clean one.
template <class Setup>
void expectEveryCutToMatchACleanRun(Setup setup, const std::vector<int64_t>& expected) {
  setup();
  ASSERT_EQ(dating::dateAndPublish().published, expected.size());
  ASSERT_EQ(loggedStarts(), expected);
  const int total = fake::mutations;

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= total; ++cut) {
      setup();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      dating::dateAndPublish();
      fake::resetCut();                                    // the restart
      timeSource::begin();                                 // a deep-sleep wake keeps the span
      timeSource::recordStep(TRUE0 + 6000, TRUE0 + 6100);  // a second step before the retry

      const auto result = dating::dateAndPublish();
      const std::string where = "cut " + std::to_string(cut) + (half ? " half" : "");
      ASSERT_TRUE(result.ok) << where;
      EXPECT_EQ(result.held, 0u) << where;
      EXPECT_EQ(loggedStarts(), expected) << where;
      EXPECT_EQ(sidecarRecords(), expected.size()) << where;
    }
  }
}

}  // namespace

TEST_F(DatingTest, AnyCutLeavesEveryStartWhereACleanRunPutsIt) {
  // Three spans, 40 sessions: two batches.
  auto setup = [&] {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    const uint32_t first = powerOn();
    const uint32_t second = powerOn();
    const uint32_t third = powerOn();
    for (int i = 0; i < 12; ++i) hold(make(FLOOR + 100 + i * 200, first));
    for (int i = 0; i < 12; ++i) hold(make(FLOOR + 100 + i * 200, second));
    for (int i = 0; i < 16; ++i) hold(make(FLOOR + 50 + i * 200, third));
    timeSource::recordStep(FLOOR + 5000, TRUE0 + 5000);
    fake::resetCut();
  };
  setup();
  ASSERT_EQ(dating::dateAndPublish().published, 40u);
  const std::vector<int64_t> expected = loggedStarts();
  ASSERT_EQ(std::set<int64_t>(expected.begin(), expected.end()).size(), 40u);
  expectEveryCutToMatchACleanRun(setup, expected);
}

TEST_F(DatingTest, ASpanSplitAcrossTwoBatchesIsNotMovedByTheFirstBatchBeingPublished) {
  // One earlier span of 40 sessions (a batch holds 32), then the current span. The second batch must land
  // exactly where a single pass would put it: counted back from the end of the span, not from what is left.
  const int64_t anchor = TRUE0 + 50;
  const int64_t maxEnd = FLOOR + 100 + 39 * 200 + 60;
  std::vector<int64_t> expected;
  for (int i = 0; i < 40; ++i) expected.push_back(anchor - (maxEnd - (FLOOR + 100 + i * 200)));
  expected.push_back(TRUE0 + 50);
  expected.push_back(TRUE0 + 250);
  std::sort(expected.begin(), expected.end());

  auto setup = [&] {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    const uint32_t earlier = powerOn();
    const uint32_t current = powerOn();
    for (int i = 0; i < 40; ++i) hold(make(FLOOR + 100 + i * 200, earlier));
    hold(make(FLOOR + 50, current));
    hold(make(FLOOR + 250, current));
    timeSource::recordStep(FLOOR + 5000, TRUE0 + 5000);
    fake::resetCut();
  };
  expectEveryCutToMatchACleanRun(setup, expected);
}

namespace {
struct Announced {
  int64_t start;
  int64_t rawStart;
  bool hasPluginDoc;
};
std::vector<Announced> announced;
void onPublished(const Held& held, const int64_t datedStart) {
  announced.push_back({datedStart, held.rawStart, held.hasPluginDoc});
}
}  // namespace

TEST_F(DatingTest, EachPublishedSessionIsAnnouncedOnceWithItsDatedStart) {
  announced.clear();
  dating::setPublished(onPublished);
  Held a = make(FLOOR + 100, span);
  a.hasPluginDoc = true;
  hold(a);
  hold(make(FLOOR + 300, span));
  timeSource::recordStep(FLOOR + 500, TRUE0 + 500);

  EXPECT_EQ(dating::dateAndPublish().published, 2u);
  ASSERT_EQ(announced.size(), 2u);
  EXPECT_EQ(announced[0].start, FLOOR + 100 + DELTA);
  EXPECT_EQ(announced[0].rawStart, FLOOR + 100);
  EXPECT_TRUE(announced[0].hasPluginDoc);
  EXPECT_EQ(announced[1].start, FLOOR + 300 + DELTA);
  EXPECT_FALSE(announced[1].hasPluginDoc);

  EXPECT_EQ(dating::dateAndPublish().published, 0u);  // nothing left, nothing announced again
  EXPECT_EQ(announced.size(), 2u);
}

TEST_F(DatingTest, ABacklogQueuesAtMostTheEventBudgetPerCallButPublishesEverySession) {
  announced.clear();
  dating::setPublished(onPublished);
  const int total = dating::MAX_ANNOUNCED_PER_CALL + 4;
  for (int i = 0; i < total; ++i) hold(make(FLOOR + 100 + i * 200, span));
  timeSource::recordStep(FLOOR + 5000, TRUE0 + 5000);

  const dating::Result result = dating::dateAndPublish();
  EXPECT_EQ(result.published, total);
  EXPECT_EQ(result.announced, dating::MAX_ANNOUNCED_PER_CALL);
  ASSERT_EQ(announced.size(), static_cast<size_t>(dating::MAX_ANNOUNCED_PER_CALL));
  EXPECT_EQ(announced[0].rawStart, FLOOR + 100);  // oldest first, in order

  EXPECT_EQ(dating::dateAndPublish().announced, 0u);  // the budget is per call, and nothing is left to announce
  EXPECT_EQ(announced.size(), static_cast<size_t>(dating::MAX_ANNOUNCED_PER_CALL));
}

TEST_F(DatingTest, NothingIsAnnouncedWhileNoStepHasArrived) {
  announced.clear();
  dating::setPublished(onPublished);
  hold(make(FLOOR + 100, span));
  EXPECT_TRUE(dating::dateAndPublish().waiting);
  EXPECT_TRUE(announced.empty());
}

TEST_F(DatingTest, AnyCutAnnouncesASessionAtMostOnceAndACleanRunAnnouncesAll) {
  auto setup = [&] {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    span = powerOn();
    announced.clear();
    hold(make(FLOOR + 100, span));
    hold(make(FLOOR + 300, span));
    hold(make(FLOOR + 500, span));
    timeSource::recordStep(FLOOR + 600, TRUE0 + 600);
  };
  dating::setPublished(onPublished);
  setup();
  ASSERT_EQ(dating::dateAndPublish().published, 3u);
  ASSERT_EQ(announced.size(), 3u);
  const int total = fake::mutations;

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= total; ++cut) {
      setup();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      dating::dateAndPublish();
      fake::resetCut();
      timeSource::begin();
      dating::dateAndPublish();  // the retry after the restart
      const std::string where = "cut " + std::to_string(cut) + (half ? " half" : "");
      std::set<int64_t> seen;
      for (const auto& a : announced) EXPECT_TRUE(seen.insert(a.start).second) << where << ": announced twice";
      EXPECT_LE(announced.size(), 3u) << where;
    }
  }
}

// The entry form runs the 10-minute check first. X4: the manual clock lives in RTC memory.
class ManualCheckDatingTest : public DatingTest {
 protected:
  // Two held sessions, a manual set at raw FLOOR + 1000, then the first network time with `drift` seconds off.
  void x4Scenario(const int64_t drift) {
    hold(make(FLOOR + 100, span));
    hold(make(FLOOR + 300, span, 0, 120, 9));
    fake::rawTime = FLOOR + 1000;
    ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
    offset = MANUAL - (FLOOR + 1000);
    sntpStep(FLOOR + 2000, FLOOR + 2000 + offset + drift);
  }
  int64_t offset = 0;
};

TEST_F(ManualCheckDatingTest, X4DriftJustUnderTheToleranceKeepsTheManualDates) {
  x4Scenario(599);
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_FALSE(result.waiting);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + offset, FLOOR + 300 + offset}));

  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  EXPECT_FALSE(manualClock::checkPending());
  manualClock::CheckResult last{};
  ASSERT_TRUE(manualClock::lastCheck(last));
  EXPECT_EQ(last.outcome, manualClock::Outcome::ACCEPTED);
  EXPECT_EQ(last.diff, 599);
}

TEST_F(ManualCheckDatingTest, X4DriftJustOverTheToleranceMovesTheSessionsByTheDifference) {
  x4Scenario(601);
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 2u);
  // manualStart + diff is raw + the step's delta.
  const int64_t delta = offset + 601;
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + delta, FLOOR + 300 + delta}));

  int64_t now;
  EXPECT_FALSE(manualClock::now(now));
  manualClock::CheckResult last{};
  ASSERT_TRUE(manualClock::lastCheck(last));
  EXPECT_EQ(last.outcome, manualClock::Outcome::CORRECTED);
  EXPECT_EQ(last.diff, 601);
}

TEST_F(ManualCheckDatingTest, NothingIsLoggedWhileTheCheckWaitsForNetworkTime) {
  hold(make(FLOOR + 100, span));
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_TRUE(result.waiting);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(result.held, 1u);
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());
}

TEST_F(ManualCheckDatingTest, NothingIsLoggedWhileAStepIsUnderWayAndTheCheckIsPending) {
  hold(make(FLOOR + 100, span));
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  sntpStep(FLOOR + 2000, MANUAL + 1000);
  timeSource::beginStep();  // a second step starts: the snapshot is not stable
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.waiting);
  EXPECT_EQ(result.held, 1u);
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());
  timeSource::recordStep(MANUAL + 1000, MANUAL + 1010);
}

TEST_F(ManualCheckDatingTest, ARepeatedCallNeverMovesASessionTwice) {
  x4Scenario(601);
  ASSERT_EQ(dating::dateAndPublish().published, 2u);
  const std::string log = fake::contents(SessionLogReader::LOG_PATH);
  const auto again = dating::dateAndPublish();
  EXPECT_TRUE(again.ok);
  EXPECT_EQ(again.published, 0u);
  EXPECT_EQ(fake::contents(SessionLogReader::LOG_PATH), log);
}

TEST_F(ManualCheckDatingTest, AnyCutNeverMovesASessionTwice) {
  const int64_t offsetNow = MANUAL - (FLOOR + 1000);
  auto setup = [&] {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::chipNow = 0;
    span = powerOn();
    manualClock::detail::reset();
    hold(make(FLOOR + 100, span));
    hold(make(FLOOR + 300, span, 0, 120, 9));
    fake::rawTime = FLOOR + 1000;
    ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
    sntpStep(FLOOR + 2000, FLOOR + 2000 + offsetNow + 601);
    fake::resetCut();
  };
  const int64_t delta = offsetNow + 601;
  expectEveryCutToMatchACleanRun(setup, {FLOOR + 100 + delta, FLOOR + 300 + delta});
}

// A chip board: the manual offset is in NVS against the chip and survives power losses until the check.
TEST_F(ManualCheckDatingTest, ChipBoardAcrossAPowerLossMovesBothSpansByTheSameDifference) {
  for (const int64_t drift : {601, 599}) {
    SetUp();
    fake::chipNow = CHIP;
    fake::rawTime = FLOOR + 1000;
    hold(make(FLOOR + 100, span));
    ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
    const int64_t chipOffset = MANUAL - CHIP;
    const int64_t firstManual = FLOOR + 100 + (MANUAL - (FLOOR + 1000));

    span = powerOn();  // the power went: the record stays in NVS
    manualClock::detail::reset();
    fake::rawTime = FLOOR + 200;
    fake::chipNow = CHIP + 300;
    int64_t rawOffset = 0;
    uint32_t generation = 0;
    ASSERT_TRUE(manualClock::rawOffset(rawOffset, generation));
    Held later = make(FLOOR + 250, span);
    later.manualStart = later.rawStart + rawOffset;
    later.manualGeneration = generation;
    hold(later);
    EXPECT_EQ(later.manualStart, CHIP + 300 + chipOffset + 50);

    fake::chipNow = CHIP + 600;
    sntpStep(FLOOR + 400, CHIP + 600 + chipOffset + drift);
    const auto result = dating::dateAndPublish();
    const int64_t move = drift > 600 ? drift : 0;
    EXPECT_TRUE(result.ok) << drift;
    EXPECT_EQ(result.published, 2u) << drift;
    EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{firstManual + move, later.manualStart + move})) << drift;
    EXPECT_TRUE(manualClock::chipWriteDue()) << drift;
    EXPECT_FALSE(manualClock::checkPending()) << drift;
  }
}

// The clock keeps running in sleep (clockPolicy::keepsClock): a session is dated by the sync that followed it, from
// the saved corrections. Two syncs 12 h apart, the second with a 36 minute correction: 180 s for each hour.
namespace {
constexpr int64_t H = 3600;
constexpr int64_t DRIFT = 2160;  // the correction of the second sync
constexpr int64_t SECOND_BEFORE = TRUE0 + 500 + 12 * H;
constexpr int64_t LATE = TRUE0 + 500 + H;  // a session 1 h after the first sync
constexpr int64_t SHARE = 180;             // its part of DRIFT

std::vector<Held> heldNow() {
  std::vector<Held> out;
  heldSessions::forEach(
      [](void* context, const Held& held) {
        static_cast<std::vector<Held>*>(context)->push_back(held);
        return true;
      },
      &out);
  return out;
}
}  // namespace

class PolicyOnDatingTest : public DatingTest {
 protected:
  void SetUp() override {
    DatingTest::SetUp();
    fake::keepsClock = true;
  }
  static void firstSync() { sntpStep(FLOOR + 500, TRUE0 + 500); }
  static void secondSync() { sntpStep(SECOND_BEFORE, SECOND_BEFORE + DRIFT); }
};

TEST_F(PolicyOnDatingTest, EachSessionIsDatedByTheSyncThatFollowedIt) {
  hold(make(FLOOR + 100, span, 0));
  firstSync();
  hold(make(LATE, span, 1));
  secondSync();

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_FALSE(result.waiting);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(result.held, 0u);
  // The first session gets the whole first correction, the other its part of the second one.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, LATE + SHARE}));
}

TEST_F(PolicyOnDatingTest, ASessionWithNoLaterSyncStaysHeldAndTheNextSyncDatesItNeverAtItsRawStart) {
  firstSync();
  hold(make(LATE, span, 1));

  auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_FALSE(result.waiting);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(result.held, 1u);
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());

  secondSync();
  result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(result.held, 0u);
  const auto starts = loggedStarts();
  ASSERT_EQ(starts.size(), 1u);
  EXPECT_EQ(starts[0], LATE + SHARE);
  EXPECT_NE(starts[0], LATE);
}

TEST_F(PolicyOnDatingTest, ADeepSleepAndASaveBetweenEachStepAndTheDatingChangeNothing) {
  hold(make(FLOOR + 100, span, 0));
  firstSync();
  timeSource::begin();  // a deep-sleep wake keeps the span
  ASSERT_TRUE(stepLog::save());
  hold(make(LATE, span, 1));
  secondSync();
  timeSource::begin();
  ASSERT_TRUE(stepLog::save());

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, LATE + SHARE}));
}

TEST_F(PolicyOnDatingTest, ABatteryCutBeforeTheNextSyncPublishesTheSessionAtItsOwnRawStart) {
  const uint32_t earlier = span;
  firstSync();
  const int64_t raw = SECOND_BEFORE;  // 12 h after the sync, held in generation 1
  hold(make(raw, earlier, 1));

  span = powerOn();  // the battery was cut
  ASSERT_NE(span, earlier);
  // Two days later the raw clock restarts from the floor; the first sync of the new span finds it 2 days slow.
  sntpStep(raw + 100, raw + 100 + 2 * 24 * H);

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{raw}));
}

TEST_F(PolicyOnDatingTest, ACutAfterTheSecondCorrectionWasSavedStillDatesBothSessionsOfTheEarlierSpan) {
  hold(make(FLOOR + 100, span, 0));
  firstSync();
  hold(make(LATE, span, 1));
  secondSync();
  ASSERT_TRUE(stepLog::save());

  span = powerOn();  // the battery was cut before the dating
  sntpStep(SECOND_BEFORE + DRIFT + 100, SECOND_BEFORE + DRIFT + 100 + 3 * 24 * H);

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 2u);
  // The generation 1 session shares the saved correction; the generation 0 one gets its whole first correction,
  // not a place counted back from the new span.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, LATE + SHARE}));
}

TEST_F(PolicyOnDatingTest, ASpanWithoutASyncIsNotLaidOutAfterALaterSpanWithASavedCorrection) {
  hold(make(FLOOR + 100, span, 0));  // this power-on never syncs
  span = powerOn();
  hold(make(FLOOR + 1000, span, 0));
  firstSync();
  ASSERT_TRUE(stepLog::save());
  span = powerOn();  // the battery was cut between the save and the dating
  sntpStep(SECOND_BEFORE, SECOND_BEFORE + 3 * 24 * H);

  EXPECT_EQ(dating::dateAndPublish().published, 2u);
  // The synced span has its exact start; the 60 s session of the span before it ends there.
  const int64_t exact = FLOOR + 1000 + DELTA;
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{exact - 60, exact}));
}

TEST_F(PolicyOnDatingTest, ADamagedCorrectionFileWithTheStepAlreadyInPublishesTheSessionAtItsRawStart) {
  firstSync();
  hold(make(LATE, span, 1));
  secondSync();
  ASSERT_TRUE(stepLog::save());
  std::string bytes = fake::contents(stepLog::PATH);
  ASSERT_FALSE(bytes.empty());
  bytes[10] = static_cast<char>(bytes[10] ^ 0xFF);
  fake::add(stepLog::PATH, bytes);

  // The documented fallback: the correction is lost although its step came.
  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{LATE}));
}

TEST_F(DatingTest, WithThePolicyOffASessionAfterASyncKeepsItsRawStartAndNoCorrectionFileIsMade) {
  hold(make(FLOOR + 100, span, 0));
  sntpStep(FLOOR + 500, TRUE0 + 500);
  hold(make(LATE, span, 1));
  sntpStep(SECOND_BEFORE, SECOND_BEFORE + DRIFT);

  const auto result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(result.held, 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA, LATE}));
  EXPECT_FALSE(Storage.exists(stepLog::PATH));
  EXPECT_FALSE(Storage.exists(stepLog::TEMP_PATH));
  EXPECT_FALSE(Storage.exists(stepLog::BACKUP_PATH));
}

TEST_F(PolicyOnDatingTest, AnyCutLeavesEachSessionLoggedOnceAtItsCorrectedStart) {
  auto setup = [&] {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    span = powerOn();
    hold(make(FLOOR + 100, span, 0));
    firstSync();
    hold(make(LATE, span, 1));
    secondSync();
    fake::resetCut();
  };
  expectEveryCutToMatchACleanRun(setup, {FLOOR + 100 + DELTA, LATE + SHARE});
}

TEST_F(PolicyOnDatingTest, AManualSetGivesNoManualStartToASessionThatASyncAlreadyCorrected) {
  const uint32_t earlier = span;
  hold(make(FLOOR + 100, earlier, 0));
  firstSync();
  ASSERT_TRUE(stepLog::save());  // the earlier span's first correction is saved

  span = powerOn();  // the battery was cut
  hold(make(FLOOR + 50, span, 0));
  sntpStep(FLOOR + 200, TRUE0 + 3 * 24 * H + 200);  // generation 1 now in the current span

  const int64_t rawNow = FLOOR + 400;
  ASSERT_TRUE(dating::applyManual(dating::Inputs{true, span, rawNow, rawNow + 1200, 1}, 7));
  const auto records = heldNow();
  ASSERT_EQ(records.size(), 2u);
  for (const Held& held : records) {
    EXPECT_EQ(held.manualStart, 0) << "span " << held.span;
    EXPECT_EQ(held.manualGeneration, 0u) << "span " << held.span;
  }
}

TEST_F(PolicyOnDatingTest, AManualSetStillGivesAManualStartToASessionBeforeAnySync) {
  hold(make(FLOOR + 100, span, 0));
  const int64_t rawNow = FLOOR + 400;
  ASSERT_TRUE(dating::applyManual(dating::Inputs{true, span, rawNow, rawNow + 1200, 0}, 7));
  const auto records = heldNow();
  ASSERT_EQ(records.size(), 1u);
  EXPECT_EQ(records[0].manualStart, FLOOR + 100 + 1200);
  EXPECT_EQ(records[0].manualGeneration, 7u);
}
