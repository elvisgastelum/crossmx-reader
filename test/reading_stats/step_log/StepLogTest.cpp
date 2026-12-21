// The correction file of past syncs: what is queued, what the file holds, what a power cut leaves, what is pruned.
#include <Arduino.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <memory>
#include <string>

#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"

using heldSessions::Held;
using stepLog::Corrections;
using timeSource::Correction;

namespace {

constexpr int64_t T0 = 1780000000;  // a network time
constexpr int64_t H = 3600;

// A power loss: the RTC records are gone and the next span id comes from the NVS counter.
uint32_t powerOn() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
  return timeSource::snapshot().span;
}

std::unique_ptr<Corrections> loaded() {
  auto log = std::make_unique<Corrections>();
  EXPECT_TRUE(stepLog::load(*log));
  return log;
}

size_t queued() {
  Correction items[timeSource::MAX_PENDING];
  return timeSource::pendingCorrections(items);
}

size_t occurrences(const Corrections& log, const uint32_t span, const uint32_t generation) {
  size_t n = 0;
  for (size_t i = 0; i < log.count; ++i) {
    if (log.items[i].span == span && log.items[i].generation == generation) ++n;
  }
  return n;
}

void expectEqual(const Correction& actual, const Correction& expected) {
  EXPECT_EQ(actual.span, expected.span);
  EXPECT_EQ(actual.generation, expected.generation);
  EXPECT_EQ(actual.previousSync, expected.previousSync);
  EXPECT_EQ(actual.before, expected.before);
  EXPECT_EQ(actual.after, expected.after);
}

Held make(const int64_t raw, const uint32_t span, const uint32_t generation) {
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

void hold(const Held& held) { ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED); }

class StepLogTest : public ::testing::Test {
 protected:
  void SetUp() override {
    timeSource::detail::pending = timeSource::PendingRecord{};  // begin() clears it only with the policy on
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::keepsClock = false;
    span = powerOn();
  }
  void TearDown() override { fake::keepsClock = false; }

  // The file holds correction 1 (generation 0, this span); correction 2 (generation 1) waits in the queue.
  void arrangeFileAndQueue() {
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    span = powerOn();
    fake::keepsClock = true;
    timeSource::recordStep(T0, T0 + 600);
    ASSERT_TRUE(stepLog::save());
    timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);
    fake::resetCut();
  }

  // Two corrections of the span that was current are saved. Then a power loss starts a new span, with its first
  // correction queued.
  uint32_t arrangeAnEarlierSpan() {
    fake::keepsClock = true;
    const uint32_t earlier = span;
    timeSource::recordStep(T0, T0 + 600);
    timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);
    EXPECT_TRUE(stepLog::save());
    span = powerOn();
    timeSource::recordStep(T0 + 72 * H, T0 + 72 * H + 60);
    return earlier;
  }

  using Damage = void (*)(std::string& bytes);

  // A file that cannot be trusted reads as empty, and the next save with a queued correction replaces it.
  void expectADamagedFileToBeReplaced(const Damage damage) {
    fake::keepsClock = true;
    timeSource::recordStep(T0, T0 + 600);
    ASSERT_TRUE(stepLog::save());
    std::string bytes = fake::contents(stepLog::PATH);
    damage(bytes);
    fake::add(stepLog::PATH, bytes);
    EXPECT_EQ(loaded()->count, 0u);

    timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);
    auto log = loaded();
    ASSERT_EQ(log->count, 1u);  // the queue only
    EXPECT_EQ(occurrences(*log, span, 1), 1u);

    ASSERT_TRUE(stepLog::save());
    bytes = fake::contents(stepLog::PATH);
    ASSERT_EQ(bytes.size(), size_t{4 + 32 + 4});
    EXPECT_EQ(static_cast<uint8_t>(bytes[0]), stepLog::VERSION);
    EXPECT_EQ(queued(), 0u);
    log = loaded();
    ASSERT_EQ(log->count, 1u);
    EXPECT_EQ(occurrences(*log, span, 1), 1u);
  }

  uint32_t span = 0;
};

}  // namespace

TEST_F(StepLogTest, WithThePolicyOnAStepIsQueuedWithItsSpanGenerationAndPreviousSync) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);

  Correction items[timeSource::MAX_PENDING];
  ASSERT_EQ(timeSource::pendingCorrections(items), 2u);
  expectEqual(items[0], Correction{span, 0, 0, T0, T0 + 600});  // the first step has no previous sync
  expectEqual(items[1], Correction{span, 1, T0 + 600, T0 + 12 * H, T0 + 12 * H + 2160});
}

TEST_F(StepLogTest, WithThePolicyOffNothingIsQueuedAndNoFileIsTouched) {
  timeSource::recordStep(T0, T0 + 600);
  EXPECT_EQ(queued(), 0u);

  EXPECT_TRUE(stepLog::save());
  auto log = std::make_unique<Corrections>();
  log->count = 7;
  EXPECT_TRUE(stepLog::load(*log));
  EXPECT_EQ(log->count, 0u);
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_FALSE(Storage.exists(stepLog::PATH));
  EXPECT_TRUE(fake::files.empty());
}

TEST_F(StepLogTest, SaveMovesTheQueueToTheFileAndLoadReadsItBackFieldByField) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);
  timeSource::recordStep(T0 + 30 * H, T0 + 30 * H - 90);

  ASSERT_TRUE(stepLog::save());
  const std::string bytes = fake::contents(stepLog::PATH);
  ASSERT_EQ(bytes.size(), size_t{4 + 32 * 3 + 4});
  EXPECT_EQ(static_cast<uint8_t>(bytes[0]), stepLog::VERSION);
  EXPECT_EQ(queued(), 0u);

  auto log = loaded();
  ASSERT_EQ(log->count, 3u);
  expectEqual(log->items[0], Correction{span, 0, 0, T0, T0 + 600});
  expectEqual(log->items[1], Correction{span, 1, T0 + 600, T0 + 12 * H, T0 + 12 * H + 2160});
  expectEqual(log->items[2], Correction{span, 2, T0 + 12 * H + 2160, T0 + 30 * H, T0 + 30 * H - 90});
}

TEST_F(StepLogTest, ASecondSaveWithAnEmptyQueueWritesNothing) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  ASSERT_TRUE(stepLog::save());
  const std::string bytes = fake::contents(stepLog::PATH);

  fake::resetCut();
  EXPECT_TRUE(stepLog::save());
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(fake::contents(stepLog::PATH), bytes);
}

TEST_F(StepLogTest, ACorrectionSurvivesADeepSleepBeforeAndAfterTheSave) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  timeSource::begin();  // a deep-sleep wake: the RTC records stay
  ASSERT_EQ(timeSource::snapshot().span, span);
  ASSERT_TRUE(stepLog::save());
  timeSource::begin();

  auto log = loaded();
  ASSERT_EQ(log->count, 1u);
  expectEqual(*log->find(span, 0), Correction{span, 0, 0, T0, T0 + 600});
}

TEST_F(StepLogTest, ACorrectionIsFoundInTheQueueAfterADeepSleepBeforeAnySave) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  timeSource::begin();

  EXPECT_FALSE(Storage.exists(stepLog::PATH));
  auto log = loaded();
  ASSERT_EQ(log->count, 1u);
  EXPECT_NE(log->find(span, 0), nullptr);
}

TEST_F(StepLogTest, AFileWithAnUnknownVersionReadsAsEmptyAndTheNextSaveReplacesIt) {
  expectADamagedFileToBeReplaced([](std::string& bytes) { bytes[0] = static_cast<char>(stepLog::VERSION + 1); });
}

TEST_F(StepLogTest, AFileWithAFlippedPayloadByteReadsAsEmptyAndTheNextSaveReplacesIt) {
  expectADamagedFileToBeReplaced([](std::string& bytes) { bytes[10] = static_cast<char>(bytes[10] ^ 0xFF); });
}

TEST_F(StepLogTest, ATruncatedFileReadsAsEmptyAndTheNextSaveReplacesIt) {
  expectADamagedFileToBeReplaced([](std::string& bytes) { bytes.resize(bytes.size() - 5); });
}

TEST_F(StepLogTest, AnEmptyFileReadsAsEmptyAndTheNextSaveReplacesIt) {
  expectADamagedFileToBeReplaced([](std::string& bytes) { bytes.clear(); });
}

TEST_F(StepLogTest, OnlyTheBackupLeftByACutIsReadAndTheNextSaveKeepsItsCorrections) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  ASSERT_TRUE(stepLog::save());
  ASSERT_TRUE(Storage.rename(stepLog::PATH, stepLog::BACKUP_PATH));

  auto log = loaded();
  ASSERT_EQ(log->count, 1u);
  EXPECT_NE(log->find(span, 0), nullptr);

  timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);
  ASSERT_TRUE(stepLog::save());
  EXPECT_TRUE(Storage.exists(stepLog::PATH));
  EXPECT_FALSE(Storage.exists(stepLog::BACKUP_PATH));
  EXPECT_EQ(fake::contents(stepLog::PATH).size(), size_t{4 + 32 * 2 + 4});
  log = loaded();
  EXPECT_EQ(log->count, 2u);
  EXPECT_EQ(occurrences(*log, span, 0), 1u);
  EXPECT_EQ(occurrences(*log, span, 1), 1u);
}

TEST_F(StepLogTest, AnOlderBackupBesideTheFileIsRemovedAndNeverComesBack) {
  arrangeFileAndQueue();
  const std::string older = fake::contents(stepLog::PATH);
  ASSERT_TRUE(stepLog::save());
  fake::add(stepLog::BACKUP_PATH, older);  // a cut before replaceFile removed it
  timeSource::recordStep(T0 + 24 * H, T0 + 24 * H + 60);

  fake::cutAfter = 1;  // the save dies right after it settled the backup
  EXPECT_FALSE(stepLog::save());
  fake::resetCut();
  EXPECT_FALSE(Storage.exists(stepLog::BACKUP_PATH));
  EXPECT_EQ(loaded()->count, 3u);  // two from the file, one still queued
}

TEST_F(StepLogTest, ALostClockKeepsTheUnsavedCorrectionsAndALostMemoryDoesNot) {
  fake::keepsClock = true;
  const uint32_t earlier = span;
  timeSource::recordStep(T0, T0 + 600);
  timeSource::begin(/*clockLost=*/true);
  ASSERT_NE(timeSource::snapshot().span, earlier);
  EXPECT_NE(loaded()->find(earlier, 0), nullptr);

  powerOn();
  EXPECT_EQ(queued(), 0u);
}

TEST_F(StepLogTest, AnyPowerCutInASaveLeavesBothCorrectionsReadableAndNoneTwice) {
  arrangeFileAndQueue();
  ASSERT_TRUE(stepLog::save());
  const int total = fake::mutations;
  ASSERT_GT(total, 0);

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= total; ++cut) {
      arrangeFileAndQueue();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      stepLog::save();
      fake::resetCut();  // a restart: the queue is still in RTC memory
      const std::string where = "cut " + std::to_string(cut) + (half ? " half" : "");

      auto log = loaded();
      EXPECT_EQ(occurrences(*log, span, 0), 1u) << where;
      EXPECT_EQ(occurrences(*log, span, 1), 1u) << where;

      EXPECT_TRUE(stepLog::save()) << where;
      log = loaded();
      EXPECT_EQ(log->count, 2u) << where;
      EXPECT_EQ(occurrences(*log, span, 0), 1u) << where;
      EXPECT_EQ(occurrences(*log, span, 1), 1u) << where;
    }
  }
}

TEST_F(StepLogTest, AnyPowerCutThatAlsoLosesTheQueueStillLeavesTheFirstCorrection) {
  arrangeFileAndQueue();
  ASSERT_TRUE(stepLog::save());
  const int total = fake::mutations;

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= total; ++cut) {
      arrangeFileAndQueue();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      stepLog::save();
      fake::resetCut();
      timeSource::detail::pending = timeSource::PendingRecord{};  // a power loss: the RTC queue is gone too
      const std::string where = "cut " + std::to_string(cut) + (half ? " half" : "");

      const auto log = loaded();
      EXPECT_EQ(occurrences(*log, span, 0), 1u) << where;
      expectEqual(*log->find(span, 0), Correction{span, 0, 0, T0, T0 + 600});
    }
  }
}

TEST_F(StepLogTest, ACorrectionOfAnEarlierSpanIsDroppedWhenNoHeldSessionNeedsIt) {
  const uint32_t earlier = arrangeAnEarlierSpan();
  ASSERT_TRUE(stepLog::save());

  const auto log = loaded();
  ASSERT_EQ(log->count, 1u);
  EXPECT_NE(log->find(span, 0), nullptr);
  EXPECT_EQ(log->find(earlier, 0), nullptr);
  EXPECT_EQ(log->find(earlier, 1), nullptr);
}

TEST_F(StepLogTest, ACorrectionOfAnEarlierSpanStaysWhileAnUndatedHeldSessionNeedsIt) {
  const uint32_t earlier = arrangeAnEarlierSpan();
  hold(make(T0 + H, earlier, 1));
  ASSERT_TRUE(stepLog::save());

  const auto log = loaded();
  ASSERT_EQ(log->count, 2u);
  EXPECT_NE(log->find(earlier, 1), nullptr);  // the one that followed the held session
  EXPECT_EQ(log->find(earlier, 0), nullptr);
  EXPECT_NE(log->find(span, 0), nullptr);
}

TEST_F(StepLogTest, ACorrectionOfAnEarlierSpanIsDroppedOnceTheHeldRecordHasItsDatedStart) {
  const uint32_t earlier = arrangeAnEarlierSpan();
  Held dated = make(T0 + H, earlier, 1);
  dated.datedStart = T0 + H + 180;
  hold(dated);
  ASSERT_TRUE(stepLog::save());

  const auto log = loaded();
  ASSERT_EQ(log->count, 1u);
  EXPECT_EQ(log->find(earlier, 1), nullptr);
}

TEST_F(StepLogTest, ACorrectionOfAnEarlierSpanIsKeptUntilTheHeldSessionIsPublished) {
  const uint32_t earlier = arrangeAnEarlierSpan();
  hold(make(T0 + H, earlier, 1));
  ASSERT_TRUE(stepLog::save());
  ASSERT_NE(loaded()->find(earlier, 1), nullptr);

  const heldSessions::Commit commit = heldSessions::commit(
      [](void*, const Held& held, int64_t& start) {
        start = held.rawStart + 180;
        return true;
      },
      nullptr);
  ASSERT_EQ(commit.published, 1u);
  ASSERT_EQ(heldSessions::count(), 0u);

  timeSource::recordStep(T0 + 84 * H, T0 + 84 * H + 60);  // the next save
  ASSERT_TRUE(stepLog::save());
  const auto log = loaded();
  ASSERT_EQ(log->count, 2u);
  EXPECT_EQ(log->find(earlier, 1), nullptr);
  EXPECT_NE(log->find(span, 0), nullptr);
  EXPECT_NE(log->find(span, 1), nullptr);
}

TEST_F(StepLogTest, CorrectionsOfTheCurrentSpanStayEvenWithNothingHeld) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  ASSERT_TRUE(stepLog::save());
  timeSource::recordStep(T0 + 12 * H, T0 + 12 * H + 2160);
  ASSERT_TRUE(stepLog::save());

  const auto log = loaded();
  EXPECT_EQ(log->count, 2u);
  EXPECT_NE(log->find(span, 0), nullptr);
  EXPECT_NE(log->find(span, 1), nullptr);
}

TEST_F(StepLogTest, OverTheLimitInTheCurrentSpanTheOldestOneAHeldSessionNeedsIsKeptAndAnUnneededOneGoes) {
  fake::keepsClock = true;
  hold(make(T0 + 100, span, 0));  // the first correction is the one that session needs
  for (size_t i = 0; i < stepLog::MAX_CORRECTIONS; ++i) {
    timeSource::recordStep(T0 + static_cast<int64_t>(i) * H, T0 + static_cast<int64_t>(i) * H + 60);
    if (i % 4 == 3) ASSERT_TRUE(stepLog::save());  // the queue holds eight
  }
  ASSERT_EQ(loaded()->count, stepLog::MAX_CORRECTIONS);

  timeSource::recordStep(T0 + 40 * H, T0 + 40 * H + 60);  // generation 32: one over
  ASSERT_TRUE(stepLog::save());

  const auto log = loaded();
  EXPECT_EQ(log->count, stepLog::MAX_CORRECTIONS);
  EXPECT_EQ(fake::contents(stepLog::PATH).size(), stepLog::MAX_FILE_SIZE);
  EXPECT_NE(log->find(span, 0), nullptr);  // needed
  EXPECT_EQ(log->find(span, 1), nullptr);  // the oldest that nobody needs
  EXPECT_NE(log->find(span, 2), nullptr);
  EXPECT_NE(log->find(span, stepLog::MAX_CORRECTIONS), nullptr);
}

TEST_F(StepLogTest, AFullQueueKeepsTheFirstCorrections) {
  fake::keepsClock = true;
  for (size_t i = 0; i <= timeSource::MAX_PENDING; ++i) {
    timeSource::recordStep(T0 + static_cast<int64_t>(i) * H, T0 + static_cast<int64_t>(i) * H + 60);
  }

  Correction items[timeSource::MAX_PENDING];
  ASSERT_EQ(timeSource::pendingCorrections(items), timeSource::MAX_PENDING);
  for (size_t i = 0; i < timeSource::MAX_PENDING; ++i) EXPECT_EQ(items[i].generation, i);

  ASSERT_TRUE(stepLog::save());
  const auto log = loaded();
  EXPECT_EQ(log->count, timeSource::MAX_PENDING);
  EXPECT_NE(log->find(span, timeSource::MAX_PENDING - 1), nullptr);
  EXPECT_EQ(log->find(span, timeSource::MAX_PENDING), nullptr);  // the ninth step is not kept
}

TEST_F(StepLogTest, AFailedSaveReturnsFalseAndKeepsTheQueue) {
  fake::keepsClock = true;
  timeSource::recordStep(T0, T0 + 600);
  fake::cutAfter = 0;

  EXPECT_FALSE(stepLog::save());
  EXPECT_EQ(queued(), 1u);
  EXPECT_FALSE(Storage.exists(stepLog::PATH));
  EXPECT_EQ(loaded()->count, 1u);  // still readable from the queue

  fake::resetCut();
  EXPECT_TRUE(stepLog::save());
  EXPECT_EQ(queued(), 0u);
  EXPECT_EQ(loaded()->count, 1u);
}

TEST_F(StepLogTest, ADriftBuiltUpOverTwelveHoursIsSharedByTheTimeThatPassed) {
  // The clock was 36 minutes slow after 12 hours: 180 s for each hour.
  const Correction step{span, 1, T0, T0 + 12 * H, T0 + 12 * H + 2160};
  EXPECT_EQ(stepLog::correctedStart(step, T0 + H), T0 + H + 180);
  EXPECT_EQ(stepLog::correctedStart(step, T0 + 6 * H), T0 + 6 * H + 1080);
}

TEST_F(StepLogTest, TheFirstStepOfAPowerOnCountsWhole) {
  const Correction first{span, 0, 0, T0, T0 + 2160};
  EXPECT_EQ(stepLog::correctedStart(first, T0 - 5000), T0 - 5000 + 2160);
  EXPECT_EQ(stepLog::correctedStart(first, T0), T0 + 2160);
}

TEST_F(StepLogTest, ARawStartAtTheStepGetsTheWholeCorrection) {
  const Correction step{span, 1, T0, T0 + 12 * H, T0 + 12 * H + 2160};
  EXPECT_EQ(stepLog::correctedStart(step, T0 + 12 * H), T0 + 12 * H + 2160);
}

TEST_F(StepLogTest, AFastClockSharesItsNegativeCorrectionToo) {
  const Correction step{span, 1, T0, T0 + 12 * H, T0 + 12 * H - 2160};
  EXPECT_EQ(stepLog::correctedStart(step, T0 + H), T0 + H - 180);
  EXPECT_EQ(stepLog::correctedStart(step, T0 + 12 * H), T0 + 12 * H - 2160);
}

TEST_F(StepLogTest, ARawStartOutsideTheIntervalIsClamped) {
  const Correction step{span, 1, T0, T0 + 12 * H, T0 + 12 * H + 2160};
  EXPECT_EQ(stepLog::correctedStart(step, T0 - 1000), T0 - 1000);                         // before the sync: no part
  EXPECT_EQ(stepLog::correctedStart(step, T0 + 12 * H + 500), T0 + 12 * H + 500 + 2160);  // after: the whole
}

TEST_F(StepLogTest, AnIntervalOfNoLengthGivesRawPlusTheCorrection) {
  const Correction step{span, 1, T0, T0, T0 + 300};
  EXPECT_EQ(stepLog::correctedStart(step, T0 + 50), T0 + 50 + 300);
}
