#include <Arduino.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "PageSidecar.h"
#include "ReaderSession.h"
#include "SessionLogReader.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/dating/UploadDating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/session/SessionStamp.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/DeviceTime.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"
#include "sync/ReadingSessionLog.h"

namespace {

constexpr int64_t FLOOR = 1760000000;  // a raw clock restored from the floor
constexpr int64_t TRUE0 = 1780000000;  // network time the step lands on
constexpr int64_t DELTA = TRUE0 - FLOOR;
constexpr int64_t CHIP = 1790000000;
constexpr int64_t CHIP_UNSET = 946684800;  // an unset chip answers 2000-01-01
const std::string DOC = "0123456789abcdef0123456789abcdef";
const std::string TITLE = "A Book";
const std::string PATH = "/books/a.epub";

class SessionStampTest : public ::testing::Test {
 protected:
  void SetUp() override {
    timeSource::detail::pending = timeSource::PendingRecord{};  // begin() clears it only with the policy on
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake::chipNow = 0;
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    fake::keepsClock = false;
    fake::now = FLOOR;
    fake::rawTime = FLOOR;
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    span = timeSource::snapshot().span;
  }

  // Reads a session the way the reader does: a stamp at every render, a forward turn, `seconds` on.
  static ReaderSession readFor(const int64_t startRaw, const uint32_t seconds = 12) {
    ReaderSession session;
    fake::rawTime = startRaw;
    stampRender(session, 0);
    session.noteTurn(true, true);
    fake::rawTime = startRaw + seconds;
    stampRender(session, seconds * 1000);
    return session;
  }

  static void stampRender(ReaderSession& session, const uint32_t millisNow) {
    const sessionStamp::Stamp stamp = sessionStamp::take();
    session.setNextTag(stamp.tag);
    session.onRenderComplete(millisNow, stamp.epoch, stamp.fromChip, 1000);
  }

  static sessionStamp::Facts factsOf(const ReaderSession& session) {
    sessionStamp::Facts facts;
    facts.start = session.startTime();
    facts.fromChip = session.startFromChip();
    facts.tag = session.startTag();
    facts.seconds = session.durationSeconds();
    facts.pages = session.forwardPages();
    facts.startBp = session.startProgressBp();
    facts.endBp = session.endProgressBp();
    facts.logDocument = &DOC;
    facts.pluginDocument = &DOC;
    facts.title = &TITLE;
    facts.path = &PATH;
    return facts;
  }

  void TearDown() override { fake::keepsClock = false; }

  // What a new session, the stamp and the upload device time say `afterSync` seconds after a sync at TRUE0.
  struct Seen {
    timeState::State state;
    bool stampTrusted;
    sessionStamp::Disposition disposition;
    int64_t deviceTime;
    int64_t raw;
  };
  static Seen seenAfterSync(const int64_t afterSync) {
    const int64_t raw = TRUE0 + afterSync;
    fake::now = raw;
    fake::rawTime = raw;
    Seen seen{};
    seen.state = timeState::now().state;
    seen.stampTrusted = sessionStamp::take().tag.trusted;
    const ReaderSession session = readFor(raw);
    seen.disposition = sessionStamp::flushSession(factsOf(session));
    deviceTime::forSystemClockBatch(seen.deviceTime);
    seen.raw = fake::rawTime;  // the clock at the flush
    return seen;
  }

  uint32_t span = 0;
};

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  EXPECT_TRUE(reader.open(0));
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session.start);
  std::sort(out.begin(), out.end());
  return out;
}

std::vector<heldSessions::Held> heldNow() {
  std::vector<heldSessions::Held> out;
  heldSessions::forEach(
      [](void* context, const heldSessions::Held& held) {
        static_cast<std::vector<heldSessions::Held>*>(context)->push_back(held);
        return true;
      },
      &out);
  return out;
}

}  // namespace

TEST_F(SessionStampTest, AChipWithADateStampsFromTheChip) {
  sessionStamp::Inputs in;
  in.chipPlausible = true;
  in.chipEpoch = CHIP;
  in.rawNow = 400;
  in.span = 7;
  in.generation = 2;
  const auto stamp = sessionStamp::stampFrom(in);
  EXPECT_EQ(stamp.epoch, CHIP);
  EXPECT_TRUE(stamp.fromChip);
  EXPECT_TRUE(stamp.tag.trusted);
  EXPECT_EQ(stamp.tag.span, 7u);
  EXPECT_EQ(stamp.tag.generation, 2u);
}

TEST_F(SessionStampTest, WithoutAChipTheRawClockIsStampedAndNeverZero) {
  sessionStamp::Inputs in;
  in.rawNow = 400;
  in.span = 3;
  auto stamp = sessionStamp::stampFrom(in);
  EXPECT_EQ(stamp.epoch, 400);
  EXPECT_FALSE(stamp.fromChip);
  EXPECT_FALSE(stamp.tag.trusted);

  in.rawNow = 0;  // the first second after a never-synced boot
  EXPECT_EQ(sessionStamp::stampFrom(in).epoch, 1);
  in.rawNow = -5;
  EXPECT_EQ(sessionStamp::stampFrom(in).epoch, 1);

  in.rawNow = TRUE0 + 10;
  in.syncTrusted = true;
  in.generation = 1;
  stamp = sessionStamp::stampFrom(in);
  EXPECT_EQ(stamp.epoch, TRUE0 + 10);
  EXPECT_FALSE(stamp.fromChip);
  EXPECT_TRUE(stamp.tag.trusted);
}

TEST_F(SessionStampTest, TheChipStaysChipOnly) {
  fake::rawTime = FLOOR + 5;
  EXPECT_FALSE(sessionStamp::take().fromChip);  // no chip
  fake::chipNow = CHIP_UNSET;
  const auto unset = sessionStamp::take();
  EXPECT_FALSE(unset.fromChip);  // a chip with no plausible date
  EXPECT_EQ(unset.epoch, FLOOR + 5);
  timeSource::recordStep(FLOOR + 6, TRUE0);
  EXPECT_FALSE(sessionStamp::take().fromChip);  // network time never makes a stamp a chip one
  fake::chipNow = CHIP;
  const auto chip = sessionStamp::take();
  EXPECT_TRUE(chip.fromChip);
  EXPECT_EQ(chip.epoch, CHIP);
}

TEST_F(SessionStampTest, TheRouteFollowsTheStartAndTheStepsSince) {
  const sessionStamp::Tag trusted{span, 1, true};
  const sessionStamp::Tag untrusted{span, 0, false};
  using sessionStamp::Route;
  EXPECT_EQ(sessionStamp::routeFor(true, untrusted, span + 5, 9), Route::DIRECT);  // a chip start
  EXPECT_EQ(sessionStamp::routeFor(false, trusted, span, 1), Route::DIRECT);
  EXPECT_EQ(sessionStamp::routeFor(false, trusted, span, 2), Route::HOLD);  // another step since
  EXPECT_EQ(sessionStamp::routeFor(false, trusted, span + 1, 1), Route::HOLD);
  EXPECT_EQ(sessionStamp::routeFor(false, untrusted, span, 0), Route::HOLD);
  EXPECT_EQ(sessionStamp::routeFor(false, untrusted, span, 1), Route::HOLD);  // began before the step
}

TEST_F(SessionStampTest, APendingManualCheckHoldsEveryRoute) {
  const sessionStamp::Tag trusted{span, 1, true};
  const sessionStamp::Tag untrusted{span, 0, false};
  using sessionStamp::Route;
  EXPECT_EQ(sessionStamp::routeFor(true, untrusted, span, 0, true), Route::HOLD);  // a chip start
  EXPECT_EQ(sessionStamp::routeFor(false, trusted, span, 1, true), Route::HOLD);   // trusted, same generation
  EXPECT_EQ(sessionStamp::routeFor(false, untrusted, span, 0, true), Route::HOLD);
  EXPECT_EQ(sessionStamp::routeFor(true, untrusted, span, 0, false), Route::DIRECT);
  EXPECT_EQ(sessionStamp::routeFor(false, trusted, span, 1, false), Route::DIRECT);
}

TEST_F(SessionStampTest, ASessionStartedFromTheChipAppendsWithClk) {
  fake::chipNow = CHIP;
  const ReaderSession session = readFor(FLOOR);
  ASSERT_TRUE(session.isEmitWorthy());
  EXPECT_TRUE(session.startFromChip());
  EXPECT_EQ(session.startTime(), CHIP);
  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::APPEND);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(SessionStampTest, AChipWithNoDateUsesTheHoldMethodAndTheChipDirectOnceSet) {
  fake::chipNow = CHIP_UNSET;
  const ReaderSession unset = readFor(FLOOR);
  EXPECT_FALSE(unset.startFromChip());
  EXPECT_EQ(sessionStamp::flushSession(factsOf(unset)), sessionStamp::Disposition::HELD);
  EXPECT_EQ(heldSessions::count(), 1u);

  fake::chipNow = CHIP;
  const ReaderSession set = readFor(FLOOR + 100);
  EXPECT_EQ(sessionStamp::flushSession(factsOf(set)), sessionStamp::Disposition::APPEND);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(SessionStampTest, ATrustedSpanWithNoStepSinceAppendsOnTheRawClock) {
  timeSource::recordStep(FLOOR + 1, TRUE0 + 1);
  const ReaderSession session = readFor(TRUE0 + 100);
  ASSERT_TRUE(session.isEmitWorthy());
  EXPECT_FALSE(session.startFromChip());
  EXPECT_EQ(session.startTime(), TRUE0 + 100);
  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::APPEND);
}

TEST_F(SessionStampTest, AnUntrustedSpanHoldsTheSessionWithItsTags) {
  const ReaderSession session = readFor(FLOOR + 100);
  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  EXPECT_EQ(loggedStarts().size(), 0u);  // nothing reached the log

  struct Seen {
    heldSessions::Held held;
    int n = 0;
  } seen;
  heldSessions::forEach(
      [](void* context, const heldSessions::Held& held) {
        auto* out = static_cast<Seen*>(context);
        out->held = held;
        ++out->n;
        return true;
      },
      &seen);
  ASSERT_EQ(seen.n, 1);
  EXPECT_EQ(seen.held.rawStart, FLOOR + 100);
  EXPECT_EQ(seen.held.span, span);
  EXPECT_EQ(seen.held.generation, 0u);
  EXPECT_EQ(seen.held.seconds, 12u);
  EXPECT_EQ(seen.held.pages, 1);
  EXPECT_STREQ(seen.held.title, "A Book");
  EXPECT_STREQ(seen.held.path, "/books/a.epub");
  EXPECT_TRUE(seen.held.hasPluginDoc);
}

TEST_F(SessionStampTest, ANeverSyncedSessionIsKeptNotDropped) {
  fake::now = 0;  // no floor
  const ReaderSession session = readFor(400);
  ASSERT_TRUE(session.isEmitWorthy());
  EXPECT_EQ(session.startTime(), 400);
  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(SessionStampTest, ASessionUnderTenSecondsIsStillDropped) {
  const ReaderSession session = readFor(FLOOR + 100, 8);
  EXPECT_FALSE(session.isEmitWorthy());
}

TEST_F(SessionStampTest, ASessionStampedBeforeAStepAndFlushedAfterItIsShiftedByItsStartGeneration) {
  const ReaderSession session = readFor(FLOOR + 100);
  timeSource::recordStep(FLOOR + 400, TRUE0 + 400);  // the step lands after the start, before the flush
  ASSERT_TRUE(session.isEmitWorthy());
  EXPECT_EQ(session.startTag().generation, 0u);
  EXPECT_FALSE(session.startTag().trusted);

  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  const auto result = dating::dateAndPublish();
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA}));
}

TEST_F(SessionStampTest, ASessionStartedTrustedButCrossingAnotherStepIsHeldAtItsOwnGeneration) {
  timeSource::recordStep(FLOOR + 1, TRUE0 + 1);
  const ReaderSession session = readFor(TRUE0 + 100);
  timeSource::recordStep(TRUE0 + 300, TRUE0 + 290);  // a second step before the flush
  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  dating::dateAndPublish();
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0 + 100}));  // generation above 0: dated as it is
}

TEST_F(SessionStampTest, StartsStayDistinctAfterAStepBack) {
  // A starts before the step and ends up at X = FLOOR + 100 + (after - before). The step went back, so a
  // session B read after it, on network time, begins at that very X and is appended straight away.
  const ReaderSession a = readFor(FLOOR + 5000);
  const int64_t x = FLOOR + 5000 + (TRUE0 - 10 - (FLOOR + 6000));
  timeSource::recordStep(FLOOR + 6000, TRUE0 - 10);  // after - before = TRUE0 - 10 - FLOOR - 6000
  const ReaderSession b = readFor(x);
  ASSERT_EQ(b.startTime(), x);

  ASSERT_EQ(sessionStamp::flushSession(factsOf(b)), sessionStamp::Disposition::APPEND);
  ASSERT_TRUE(PageSidecar::append(b.startTime(), b.forwardPages()));
  ASSERT_TRUE(readingSessionLog::append(DOC, PATH, TITLE, b.startTime(), false, b.durationSeconds(),
                                        b.startProgressBp(), b.endProgressBp()));
  ASSERT_EQ(sessionStamp::flushSession(factsOf(a)), sessionStamp::Disposition::HELD);
  EXPECT_EQ(dating::dateAndPublish().published, 1u);

  const auto starts = loggedStarts();
  ASSERT_EQ(starts.size(), 2u);
  EXPECT_NE(starts[0], starts[1]);
}

TEST_F(SessionStampTest, ARefusedDocumentIdIsDroppedLikeTheLogDoes) {
  const ReaderSession session = readFor(FLOOR + 100);
  sessionStamp::Facts facts = factsOf(session);
  const std::string bad = "not-a-document-id";
  facts.logDocument = &bad;
  EXPECT_EQ(sessionStamp::flushSession(facts), sessionStamp::Disposition::DROPPED);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(SessionStampTest, ASessionThatBeganBeforeAStepAndRenderedAfterItKeepsTheStartGeneration) {
  ReaderSession session;
  fake::rawTime = FLOOR + 100;
  stampRender(session, 0);  // the first page, before any step
  session.noteTurn(true, true);
  timeSource::recordStep(FLOOR + 105, TRUE0 + 5);  // the step lands while the page is read
  fake::rawTime = TRUE0 + 20;
  stampRender(session, 12000);  // the next page is stamped after it
  ASSERT_TRUE(session.isEmitWorthy());
  EXPECT_EQ(session.startTime(), FLOOR + 100);
  EXPECT_EQ(session.startTag().generation, 0u);
  EXPECT_FALSE(session.startTag().trusted);

  EXPECT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  dating::dateAndPublish();
  // The step moved the clock by (TRUE0 + 5) - (FLOOR + 105): the start lands on TRUE0.
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{TRUE0}));
}

TEST_F(SessionStampTest, AHeldSessionIsDatedByTheBackgroundPassEvenWhenTheStepWasAlreadyHandled) {
  dating::detail::resetBackground();
  const ReaderSession session = readFor(FLOOR + 100);  // no step yet
  timeSource::recordStep(FLOOR + 400, TRUE0 + 400);
  dating::pollBackground(1000);  // nothing held: this generation is handled
  ASSERT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  dating::pollBackground(2000);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR + 100 + DELTA}));
}

namespace {
// The SNTP task finishes its step while a render stamp waits.
void finishTheStep() { timeSource::recordStep(FLOOR + 1, TRUE0 + 1); }
}  // namespace

TEST_F(SessionStampTest, AStampWaitsOutAStepUnderWayAndReadsItsRecord) {
  timeSource::beginStep();  // the clock may already be set, the record is not
  fake::rawTime = TRUE0 + 3;
  fake_arduino::ticks = 1000;
  fake_arduino::onDelay = [](unsigned long ticks) {
    if (ticks >= 1003) finishTheStep();
  };
  const auto stamp = sessionStamp::take();
  fake_arduino::onDelay = nullptr;

  EXPECT_TRUE(stamp.tag.trusted);  // the post-step clock is paired with the post-step record
  EXPECT_EQ(stamp.tag.generation, 1u);
  EXPECT_EQ(stamp.epoch, TRUE0 + 3);
  EXPECT_GE(fake_arduino::ticks, 1003u);
  EXPECT_LT(fake_arduino::ticks, 1010u);  // it waited for the step, no longer
}

TEST_F(SessionStampTest, AStepThatFinishesBetweenTheTwoReadsMakesTheStampRetry) {
  fake::rawTime = FLOOR + 3;
  static int reads = 0;
  reads = 0;
  fake_arduino::onDelay = nullptr;
  // The step completes while the stamp reads the chip: the first pass sees generation 0 before and 1 after.
  fake::onChipRead = [] {
    if (reads++ == 0) finishTheStep();
  };
  const auto stamp = sessionStamp::take();
  fake::onChipRead = nullptr;

  EXPECT_EQ(stamp.tag.generation, 1u);  // the second pass read the new record
  EXPECT_TRUE(stamp.tag.trusted);
  EXPECT_EQ(reads, 2);
}

TEST_F(SessionStampTest, APathTooLongForTheStoreIsHeldEmptyNotCut) {
  const ReaderSession session = readFor(FLOOR + 100);
  sessionStamp::Facts facts = factsOf(session);
  const std::string longPath = "/books/" + std::string(450, 'x') + ".epub";
  facts.path = &longPath;
  ASSERT_EQ(sessionStamp::flushSession(facts), sessionStamp::Disposition::HELD);

  heldSessions::Held seen;
  heldSessions::forEach(
      [](void* context, const heldSessions::Held& held) {
        *static_cast<heldSessions::Held*>(context) = held;
        return true;
      },
      &seen);
  EXPECT_STREQ(seen.path, "");
  EXPECT_EQ(seen.rawStart, FLOOR + 100);
}

TEST_F(SessionStampTest, AStepThatNeverFinishesStillGivesAnUntrustedStampWithTheChip) {
  timeSource::beginStep();  // never recorded
  fake::rawTime = FLOOR + 3;
  fake::chipNow = CHIP;
  const auto stamp = sessionStamp::take();
  EXPECT_TRUE(stamp.fromChip);
  EXPECT_EQ(stamp.epoch, CHIP);
  EXPECT_EQ(stamp.tag.span, span);

  fake::chipNow = 0;
  const auto raw = sessionStamp::take();
  EXPECT_FALSE(raw.fromChip);
  EXPECT_EQ(raw.epoch, FLOOR + 3);
  EXPECT_FALSE(raw.tag.trusted);
  EXPECT_EQ(raw.tag.span, span);
  timeSource::recordStep(FLOOR, TRUE0);  // leave the flag cleared for the next test
}

TEST_F(SessionStampTest, AnUntrustedSessionHeldWhileAnOffsetIsActiveCarriesItsManualStart) {
  constexpr int64_t MANUAL = 1800000000;
  fake::rawTime = FLOOR + 1000;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(MANUAL, generation), manualClock::Set::SET);
  const ReaderSession session = readFor(FLOOR + 1100);
  ASSERT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  struct Seen {
    size_t count = 0;
    uint32_t generation = 0;
  } seen;
  seen.generation = generation;
  heldSessions::forEach(
      [](void* context, const heldSessions::Held& held) {
        Seen& seen = *static_cast<Seen*>(context);
        ++seen.count;
        EXPECT_EQ(held.rawStart, FLOOR + 1100);
        EXPECT_EQ(held.manualStart, MANUAL + 100);
        EXPECT_EQ(held.manualGeneration, seen.generation);
        return true;
      },
      &seen);
  EXPECT_EQ(seen.count, 1u);
}

TEST_F(SessionStampTest, AHeldSessionWithoutAnOffsetHasNoManualStart) {
  const ReaderSession session = readFor(FLOOR + 100);
  ASSERT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  heldSessions::forEach(
      [](void*, const heldSessions::Held& held) {
        EXPECT_EQ(held.manualStart, 0);
        EXPECT_EQ(held.manualGeneration, 0u);
        return true;
      },
      nullptr);
}

TEST_F(SessionStampTest, WithThePolicyOnTheStateTheStampTheRouteAndTheDeviceTimeAllTurnAtSixHours) {
  fake::keepsClock = true;
  timeSource::recordStep(FLOOR + 1, TRUE0);

  const Seen inside = seenAfterSync(5 * 3600 + 59 * 60);
  EXPECT_EQ(inside.state, timeState::State::Trusted);
  EXPECT_TRUE(inside.stampTrusted);
  EXPECT_EQ(inside.disposition, sessionStamp::Disposition::APPEND);
  EXPECT_EQ(inside.deviceTime, inside.raw);
  EXPECT_EQ(heldSessions::count(), 0u);

  const Seen outside = seenAfterSync(6 * 3600 + 60);
  EXPECT_EQ(outside.state, timeState::State::Drifting);
  EXPECT_FALSE(outside.stampTrusted);
  EXPECT_EQ(outside.disposition, sessionStamp::Disposition::HELD);
  EXPECT_EQ(outside.deviceTime, 0);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(SessionStampTest, WithThePolicyOffEverythingStaysAsInsideTheSixHours) {
  timeSource::recordStep(FLOOR + 1, TRUE0);

  const Seen later = seenAfterSync(6 * 3600 + 60);
  EXPECT_EQ(later.state, timeState::State::Trusted);
  EXPECT_TRUE(later.stampTrusted);
  EXPECT_EQ(later.disposition, sessionStamp::Disposition::APPEND);
  EXPECT_EQ(later.deviceTime, later.raw);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(SessionStampTest, WithThePolicyOnASessionStampedBeforeASyncGetsNoManualStartFromASetMadeAfterIt) {
  fake::keepsClock = true;
  const ReaderSession session = readFor(FLOOR + 100);  // stamped in generation 0
  timeSource::recordStep(FLOOR + 500, TRUE0);          // the sync
  const int64_t later = TRUE0 + 6 * 3600 + 60;         // the sync is no longer trusted
  fake::now = later;
  fake::rawTime = later;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(later + 1200, generation), manualClock::Set::SET);

  ASSERT_EQ(sessionStamp::flushSession(factsOf(session)), sessionStamp::Disposition::HELD);
  const auto records = heldNow();
  ASSERT_EQ(records.size(), 1u);
  EXPECT_EQ(records[0].rawStart, FLOOR + 100);
  EXPECT_EQ(records[0].generation, 0u);
  EXPECT_EQ(records[0].manualStart, 0);  // the offset is over the clock after the sync, not the one it was stamped on
  EXPECT_EQ(records[0].manualGeneration, 0u);
}

TEST_F(SessionStampTest, WithThePolicyOnASessionStartedWhileDriftingIsHeldInGenerationOne) {
  fake::keepsClock = true;
  timeSource::recordStep(FLOOR + 1, TRUE0);

  const Seen outside = seenAfterSync(6 * 3600 + 60);
  EXPECT_EQ(outside.disposition, sessionStamp::Disposition::HELD);
  const auto records = heldNow();
  ASSERT_EQ(records.size(), 1u);
  EXPECT_EQ(records[0].generation, 1u);
  EXPECT_EQ(records[0].rawStart, TRUE0 + 6 * 3600 + 60);
  EXPECT_EQ(records[0].span, span);
}
