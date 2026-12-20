// A manual set over the held store: every held record gets its provisional manual start, the overlay shows
// the manual days, and network time later leaves them held.
#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#include "Dating.h"
#include "LocalStats.h"
#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

using heldSessions::Held;

namespace {

constexpr int64_t DAY = 86400;
constexpr int64_t MANUAL = 1800000000;  // 2027-01-15 08:00 UTC
constexpr int64_t RAW_NOW = 1000000;    // time() of a never-synced X4 at the set
constexpr int64_t OFFSET = MANUAL - RAW_NOW;
constexpr int64_t TRUE0 = 1810000000;

Held make(const int64_t raw, const uint32_t span, const uint32_t seconds = 600) {
  Held held;
  held.rawStart = raw;
  held.span = span;
  held.rawEnd = raw + seconds;
  held.seconds = seconds;
  held.pages = 5;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book %u", span);
  return held;
}

void hold(const Held& held) { ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED); }

std::vector<Held> allHeld() {
  std::vector<Held> out;
  EXPECT_TRUE(heldSessions::forEach(
      [](void* context, const Held& held) {
        static_cast<std::vector<Held>*>(context)->push_back(held);
        return true;
      },
      &out));
  return out;
}

void powerLoss() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
  manualClock::detail::reset();
}

int32_t dayOf(const int64_t start) { return StatsMath::localDay(start, 0); }

bool hasDay(const StatsCache::Summary& summary, const int32_t day) {
  for (size_t i = 0; i < summary.dayCount; ++i) {
    if (summary.days[i] == day) return true;
  }
  return false;
}

class ManualSetTest : public ::testing::Test {
 protected:
  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_nvs::clearKeyed();
    fake::chipNow = 0;
    fake::now = 0;
    fake::rawTime = RAW_NOW;
    powerLoss();
    third = timeSource::snapshot().span;
  }

  // Three power-ons: two earlier spans with one day-long session each, and the current span.
  void holdThreeSpans() {
    powerLoss();
    first = timeSource::snapshot().span;
    hold(make(2000, first, DAY));
    powerLoss();
    second = timeSource::snapshot().span;
    hold(make(5000, second, DAY));
    powerLoss();
    third = timeSource::snapshot().span;
    hold(make(RAW_NOW - 10, third));
    hold(make(RAW_NOW - 5, third));
  }

  static std::unique_ptr<StatsCache::Summary> overlay(const uint32_t span) {
    auto summary = std::make_unique<StatsCache::Summary>();
    summary->firstDay = StatsMath::NO_DAY;
    summary->lastDay = StatsMath::NO_DAY;
    EXPECT_TRUE(localStats::addHeld(*summary, localStats::Clock{span, false, 0, 0}));
    return summary;
  }

  uint32_t first = 0;
  uint32_t second = 0;
  uint32_t third = 0;
};

}  // namespace

TEST_F(ManualSetTest, EveryHeldRecordGetsItsManualStartAndTheGeneration) {
  holdThreeSpans();
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  int64_t offset = 0;
  uint32_t generation = 0;
  ASSERT_TRUE(manualClock::rawOffset(offset, generation));
  EXPECT_EQ(offset, OFFSET);
  EXPECT_NE(generation, 0u);

  const std::vector<Held> held = allHeld();
  ASSERT_EQ(held.size(), 4u);
  const int64_t anchor = RAW_NOW - 10 + OFFSET;
  EXPECT_EQ(held[0].manualStart, anchor - 2 * DAY);  // the oldest span ends where the newer one starts
  EXPECT_EQ(held[1].manualStart, anchor - DAY);
  EXPECT_EQ(held[2].manualStart, RAW_NOW - 10 + OFFSET);  // the current span: raw + offset
  EXPECT_EQ(held[3].manualStart, RAW_NOW - 5 + OFFSET);
  for (const Held& record : held) {
    EXPECT_EQ(record.manualGeneration, generation);
    EXPECT_EQ(record.datedStart, 0);
  }
  EXPECT_TRUE(fake::contents(SessionLogReader::LOG_PATH).empty());  // nothing reached the log
}

TEST_F(ManualSetTest, TheOverlayShowsTheHeldSessionsOnTheirManualDays) {
  holdThreeSpans();
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  const auto summary = overlay(third);
  const int32_t today = dayOf(MANUAL);
  EXPECT_EQ(summary->sessions, 4u);
  EXPECT_EQ(summary->undatedSessions, 0u);
  EXPECT_TRUE(hasDay(*summary, today));
  EXPECT_TRUE(hasDay(*summary, today - 1));
  EXPECT_TRUE(hasDay(*summary, today - 2));
  EXPECT_EQ(summary->dayCount, 3u);
}

TEST_F(ManualSetTest, AfterAPowerLossTheHeldSessionsKeepTheirManualDays) {
  holdThreeSpans();
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  powerLoss();
  int64_t now = 0;
  EXPECT_FALSE(manualClock::now(now));  // the RTC offset is gone
  const uint32_t span = timeSource::snapshot().span;
  const auto summary = overlay(span);
  const int32_t today = dayOf(MANUAL);
  EXPECT_EQ(summary->sessions, 4u);
  EXPECT_TRUE(hasDay(*summary, today));
  EXPECT_TRUE(hasDay(*summary, today - 1));
  EXPECT_TRUE(hasDay(*summary, today - 2));
}

TEST_F(ManualSetTest, NetworkTimeAfterAPowerLossCommitsTheUncheckedManualRecordsAtTheirManualDates) {
  holdThreeSpans();
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  const std::vector<Held> before = allHeld();
  powerLoss();
  const uint32_t span = timeSource::snapshot().span;
  hold(make(RAW_NOW + 100, span));  // stamped after the power loss: no manual start
  timeSource::recordStep(RAW_NOW + 200, TRUE0);

  // The check cannot run for them (the setting went with the power loss): they keep their manual dates.
  const dating::Result result = dating::dateAndPublish();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 5u);
  EXPECT_EQ(result.held, 0u);
  std::vector<int64_t> expected;
  for (size_t i = 0; i < 4; ++i) expected.push_back(before[i].manualStart);
  expected.push_back(TRUE0 - 100);  // the record without one: raw + the step
  std::vector<int64_t> logged;
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  SessionLogReader::Session session;
  while (reader.next(session)) logged.push_back(session.start);
  std::sort(logged.begin(), logged.end());
  EXPECT_EQ(logged, expected);
}

TEST_F(ManualSetTest, ASecondSetRedatesTheCurrentSpanAndKeepsTheEarlierManualStarts) {
  holdThreeSpans();
  ASSERT_EQ(manualClock::set(MANUAL), manualClock::Set::SET);
  const std::vector<Held> before = allHeld();
  uint32_t firstGeneration = 0;
  int64_t offset = 0;
  ASSERT_TRUE(manualClock::rawOffset(offset, firstGeneration));

  fake::rawTime = RAW_NOW + 60;
  constexpr int64_t LATER = MANUAL + 3 * DAY;
  ASSERT_EQ(manualClock::set(LATER), manualClock::Set::SET);
  const int64_t offset2 = LATER - (RAW_NOW + 60);
  uint32_t secondGeneration = 0;
  ASSERT_TRUE(manualClock::rawOffset(offset, secondGeneration));
  EXPECT_NE(secondGeneration, firstGeneration);

  const std::vector<Held> after = allHeld();
  ASSERT_EQ(after.size(), 4u);
  EXPECT_EQ(after[0].manualStart, before[0].manualStart);
  EXPECT_EQ(after[0].manualGeneration, firstGeneration);
  EXPECT_EQ(after[1].manualStart, before[1].manualStart);
  EXPECT_EQ(after[1].manualGeneration, firstGeneration);
  EXPECT_EQ(after[2].manualStart, RAW_NOW - 10 + offset2);
  EXPECT_EQ(after[3].manualStart, RAW_NOW - 5 + offset2);
  EXPECT_EQ(after[2].manualGeneration, secondGeneration);
  EXPECT_EQ(after[3].manualGeneration, secondGeneration);
}

TEST_F(ManualSetTest, ARejectedSetLeavesTheHeldRecordsAlone) {
  hold(make(RAW_NOW - 10, third));
  EXPECT_EQ(manualClock::set(1000), manualClock::Set::REJECTED);
  const std::vector<Held> held = allHeld();
  ASSERT_EQ(held.size(), 1u);
  EXPECT_EQ(held[0].manualStart, 0);
  EXPECT_EQ(held[0].manualGeneration, 0u);
}
