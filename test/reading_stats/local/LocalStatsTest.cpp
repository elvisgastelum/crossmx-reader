// This device's stats as the screens show them: the cache plus the held sessions at their estimated dates.
#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <memory>
#include <string>

#include "LocalStats.h"
#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"

using heldSessions::Held;
using StatsMath::NO_DAY;

namespace {

constexpr int64_t DAY = 86400;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t TODAY = 9800;       // 2026-10-30

int64_t at(const int32_t day, const int hour = 12) { return EPOCH + int64_t{day} * DAY + hour * 3600; }

Held make(const int64_t raw, const uint32_t span, const uint32_t generation = 0, const uint32_t seconds = 600,
          const uint16_t pages = 5) {
  Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = generation;
  held.rawEnd = raw + seconds;
  held.seconds = seconds;
  held.pages = pages;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book %u", span);
  return held;
}

void hold(const Held& held) { ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED); }

void logLine(const int64_t start, const uint32_t seconds = 600) {
  const std::string line =
      "{\"doc\":\"0123456789abcdef0123456789abcdef\",\"title\":\"Logged\",\"start\":" + std::to_string(start) +
      ",\"secs\":" + std::to_string(seconds) + ",\"tz\":0,\"from\":0,\"to\":100}\n";
  fake::add(SessionLogReader::LOG_PATH, fake::contents(SessionLogReader::LOG_PATH) + line);
}

std::unique_ptr<StatsCache::Summary> empty() {
  auto summary = std::make_unique<StatsCache::Summary>();
  summary->firstDay = NO_DAY;
  summary->lastDay = NO_DAY;
  return summary;
}

class LocalStatsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    fake::reset();
    fake::chipNow = 0;
    fake::now = 0;
    fake::rawTime = 500;
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    span = timeSource::snapshot().span;
  }

  uint32_t span = 0;
};

TEST_F(LocalStatsTest, StampedAfterAStepIsItsRawStart) {
  const localStats::Clock clock{span, false, 0, 0};
  EXPECT_EQ(at(TODAY), localStats::estimatedStart(make(at(TODAY), span + 3, 2), clock));
}

TEST_F(LocalStatsTest, BeforeTheFirstStepOfThisPowerOnShiftsByTheStep) {
  const localStats::Clock clock{span, true, at(TODAY - 9), at(TODAY)};
  EXPECT_EQ(at(TODAY - 9, 8) + 9 * DAY, localStats::estimatedStart(make(at(TODAY - 9, 8), span), clock));
}

TEST_F(LocalStatsTest, WithoutAStepTheFloorClockIsTheEstimate) {
  const localStats::Clock clock{span, false, 0, 0};
  EXPECT_EQ(at(TODAY - 2), localStats::estimatedStart(make(at(TODAY - 2), span), clock));
  // An earlier power-on: its step is gone, its floor clock is still a date.
  EXPECT_EQ(at(TODAY - 5), localStats::estimatedStart(make(at(TODAY - 5), span - 1), clock));
}

TEST_F(LocalStatsTest, NeverSyncedRawStartIsNoDate) {
  const localStats::Clock clock{span, false, 0, 0};
  EXPECT_EQ(0, localStats::estimatedStart(make(500, span), clock));
}

TEST_F(LocalStatsTest, ADatedRecordGivesItsDatedStart) {
  Held held = make(500, span);
  held.datedStart = at(TODAY);
  EXPECT_EQ(at(TODAY), localStats::estimatedStart(held, localStats::Clock{span, false, 0, 0}));
}

TEST_F(LocalStatsTest, HeldSessionsCountAtTheirDatesAndUndatedOnesInTheTotals) {
  hold(make(at(TODAY - 1), span, 0, 600, 7));
  hold(make(700, span, 0, 300, 2));  // never synced: no date
  auto summary = empty();
  ASSERT_TRUE(localStats::addHeld(*summary, localStats::Clock{span, false, 0, 0}));
  EXPECT_EQ(2u, summary->sessions);
  EXPECT_EQ(900u, summary->seconds);
  EXPECT_EQ(1u, summary->undatedSessions);
  EXPECT_EQ(9u, summary->pages);
  EXPECT_EQ(900u, summary->pagedSeconds);
  ASSERT_EQ(1u, summary->dayCount);
  EXPECT_EQ(TODAY - 1, summary->days[0]);
  EXPECT_EQ(600u, summary->daySeconds[0]);
}

TEST_F(LocalStatsTest, ADatedRecordIsLeftOutSoACutCannotCountItTwice) {
  Held held = make(at(TODAY), span);
  held.datedStart = at(TODAY);
  hold(held);
  auto summary = empty();
  ASSERT_TRUE(localStats::addHeld(*summary, localStats::Clock{span, false, 0, 0}));
  EXPECT_EQ(0u, summary->sessions);
}

TEST_F(LocalStatsTest, LoadOverlaysButNeverWritesTheCache) {
  logLine(at(TODAY - 3));
  ASSERT_NE(StatsCache::UpdateResult::FAILED, StatsCache::update());
  const std::string before = fake::contents(StatsCache::PATH);
  hold(make(at(TODAY - 2), span));

  auto shown = empty();
  ASSERT_TRUE(localStats::load(*shown));
  EXPECT_EQ(2u, shown->sessions);
  EXPECT_EQ(2u, shown->readingDays);
  EXPECT_EQ(2u, shown->longestRun);

  auto cached = empty();
  ASSERT_TRUE(StatsCache::load(*cached));
  EXPECT_EQ(1u, cached->sessions);
  EXPECT_EQ(StatsCache::UpdateResult::UNCHANGED, StatsCache::update());
  EXPECT_EQ(before, fake::contents(StatsCache::PATH));
}

TEST_F(LocalStatsTest, LoadFailsWithoutACache) {
  auto shown = empty();
  EXPECT_FALSE(localStats::load(*shown));
}

TEST_F(LocalStatsTest, TodayNeverSyncedHasNoDay) {
  const localStats::Today today = localStats::today();
  EXPECT_EQ(timeState::State::NeverSynced, today.state);
  EXPECT_EQ(NO_DAY, today.day);
}

TEST_F(LocalStatsTest, TodayFromTheRestoredFloorIsEstimated) {
  fake::now = at(TODAY, 9);
  fake::rawTime = at(TODAY, 9);
  const localStats::Today today = localStats::today();
  EXPECT_EQ(timeState::State::Estimated, today.state);
  EXPECT_EQ(TODAY, today.day);
}

TEST_F(LocalStatsTest, TodayAfterNetworkTimeIsTrustedWithoutAChip) {
  fake::now = at(TODAY, 9);
  fake::rawTime = at(TODAY, 9);
  timeSource::recordStep(at(TODAY, 9) - 60, at(TODAY, 9));
  const localStats::Today today = localStats::today();
  EXPECT_EQ(timeState::State::Trusted, today.state);
  EXPECT_EQ(TODAY, today.day);
}

TEST_F(LocalStatsTest, ChipBoardTodayFollowsTheChipNotTheSystemClock) {
  fake::chipNow = at(TODAY, 9);
  fake::now = at(TODAY - 3, 9);
  fake::rawTime = at(TODAY - 3, 9);
  const localStats::Today today = localStats::today();
  EXPECT_EQ(timeState::State::Trusted, today.state);
  EXPECT_EQ(TODAY, today.day);
}

// A chip board whose chip reads the wrong day, set by hand and checked against network time: the chip write is
// still due, so the chip is not a date.
TEST_F(LocalStatsTest, CheckedManualRecordWithTheChipNotYetWrittenFollowsNetworkTimeThenTheChip) {
  fake::chipNow = at(TODAY - 2, 9);
  fake::now = at(TODAY - 2, 9);
  fake::rawTime = at(TODAY - 2, 9);
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(at(TODAY, 9) - 30, generation), manualClock::Set::SET);
  fake::now = at(TODAY, 9);
  fake::rawTime = at(TODAY, 9);
  timeSource::recordStep(at(TODAY - 2, 9), at(TODAY, 9));
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  ASSERT_TRUE(manualClock::chipWriteDue());

  EXPECT_EQ(TODAY, localStats::today().day);

  fake::chipNow = at(TODAY + 1, 1);  // the chip was written, and reads a day ahead of time()
  manualClock::chipWritten();
  EXPECT_EQ(TODAY + 1, localStats::today().day);
}

}  // namespace
