// The clock step in the real SyncProcess: when each board asks the network for the time, what the step reports, and
// that a run joins Wi-Fi and dates held sessions at most once.
#include <Arduino.h>
#include <CrossPointSettings.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "ManualClock.h"
#include "NetworkTime.h"
#include "TimeSource.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/ClockSyncRun.h"
#include "readingstats/power/SyncAge.h"
#include "readingstats/sync/AutomaticSync.h"
#include "readingstats/sync/ClockStep.h"
#include "readingstats/time/StepLog.h"

namespace {

using syncProcess::Outcome;
using syncProcess::Skip;
using syncProcess::Status;
using syncProcess::StepId;
using syncProcess::Trigger;

constexpr int64_t NETWORK_TIME = 1800000000;
constexpr time_t CHIP_UNSET = 946684800;  // an unset chip answers 2000-01-01
constexpr time_t CHIP_SET = 1799990000;
constexpr unsigned long NEVER = ~0UL;
constexpr Trigger AUTOMATIC[] = {Trigger::SLEEP, Trigger::WAKE_SPLASH, Trigger::SILENT_WAKE};
constexpr Trigger ALL_TRIGGERS[] = {Trigger::SLEEP, Trigger::WAKE_SPLASH, Trigger::SILENT_WAKE, Trigger::MANUAL};

struct Fakes {
  std::vector<wifiJoin::Pick> joins;
  wifiJoin::Result joinResult = wifiJoin::Result::JOINED;
  int datings = 0;
  int statsRuns = 0;
  unsigned long answerAt = NEVER;  // the tick of the SNTP answer
  unsigned long stopAt = NEVER;    // the tick of the stop
} fakes;

void sntpTask(const unsigned long ticks) {
  if (ticks < fakes.answerAt) return;
  fakes.answerAt = NEVER;
  const int64_t before = fake::rawTime;
  fake::now = NETWORK_TIME;
  fake::rawTime = NETWORK_TIME;
  timeSource::recordStep(before, NETWORK_TIME);
}

}  // namespace

namespace wifiJoin {
Result join(const Options& options) {
  fakes.joins.push_back(options.pick);
  return fakes.joinResult;
}
}  // namespace wifiJoin
namespace clockSyncRun {
void radioOff() {}
}  // namespace clockSyncRun
namespace dating {
Result dateAndPublish(size_t, uint16_t) {
  fakes.datings++;
  return {};
}
}  // namespace dating
namespace heldSessions {
size_t count() { return 1; }
}  // namespace heldSessions
namespace stepLog {
bool save() { return true; }
}  // namespace stepLog

namespace {

class ClockStepTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fakes = Fakes{};
    fake::reset();
    fake::add(KOReaderCredentialStore::getFilePath(), "{}");
    credentialStore = KOReaderCredentialStore{};
    SETTINGS = CrossPointSettings{};
    noChip();
    fake::chipWrites = 0;
    fake::chipWriteFails = false;
    fake::now = 0;
    fake::rawTime = 400;
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    timeSource::detail::rtc = timeSource::Record{};  // a power loss
    timeSource::begin();
    fake_wifi::reset();
    fake_sntp::enabled = false;
    fake_arduino::ticks = 100000;
    fake_arduino::onDelay = sntpTask;
    fake::startSyncCalls = 0;
  }
  void TearDown() override { fake_arduino::onDelay = nullptr; }

  static void noChip() { chip(false, 0); }
  static void chip(const bool present, const time_t now) {
    fake::chipPresent = present;
    fake::chipNow = now;
  }

  // One run with the clock step and, unless `clockOnly`, a statistics step that needs Wi-Fi too.
  static syncProcess::Report run(const Trigger trigger, const bool clockOnly = false) {
    auto context = syncProcess::contextFor(trigger, static_cast<uint32_t>(fake_arduino::ticks));
    context.stop = [](void*) { return fake_arduino::ticks >= fakes.stopAt; };
    syncProcess::Steps steps;
    steps.clock = clockStep::make(context);
    if (!clockOnly) {
      steps.statsUp = {[](void*, const syncProcess::StepInput&) {
                         fakes.statsRuns++;
                         return syncProcess::StepResult{Status::DONE};
                       },
                       nullptr, syncProcess::NEED_WIFI};
    }
    return syncProcess::run(context, steps);
  }
  static void answerIn(const unsigned long ms) { fakes.answerAt = fake_arduino::ticks + ms; }
  static void expectSkipped(const syncProcess::Report& report, const Skip why) {
    EXPECT_EQ(report[StepId::CLOCK].status, Status::SKIPPED);
    EXPECT_EQ(report[StepId::CLOCK].skip, why);
    EXPECT_EQ(fake::startSyncCalls, 0);
  }
};

}  // namespace

TEST_F(ClockStepTest, WithoutAChipEveryRunAsksWithOneJoinOfItsTriggerAndOneDating) {
  for (const Trigger trigger : ALL_TRIGGERS) {
    SCOPED_TRACE(static_cast<int>(trigger));
    for (int again = 0; again < 2; again++) {
      fakes = Fakes{};
      fake::startSyncCalls = 0;
      answerIn(300);
      const auto report = run(trigger);
      EXPECT_EQ(report[StepId::CLOCK].status, Status::DONE);
      EXPECT_EQ(report.outcome, Outcome::DONE);
      EXPECT_EQ(fake::startSyncCalls, 1);
      EXPECT_EQ(fakes.joins, (std::vector<wifiJoin::Pick>{syncProcess::contextFor(trigger, 0).pick}));
      EXPECT_EQ(fakes.datings, 1);
      EXPECT_EQ(fakes.statsRuns, 1);
    }
  }
  EXPECT_EQ(SETTINGS.clockHasBeenSynced, 0);
  EXPECT_EQ(SETTINGS.saves, 0);
}

TEST_F(ClockStepTest, AnUnsetChipIsSetOnceAndThenTrusted) {
  chip(true, CHIP_UNSET);
  answerIn(300);
  EXPECT_EQ(run(Trigger::MANUAL)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(fake::chipWrites, 1);
  EXPECT_EQ(fake::chipWritten, NETWORK_TIME);
  EXPECT_EQ(SETTINGS.clockHasBeenSynced, 1);
  EXPECT_EQ(SETTINGS.saves, 1);
  EXPECT_EQ(fakes.datings, 1);

  fakes = Fakes{};
  fake::startSyncCalls = 0;
  for (const Trigger trigger : ALL_TRIGGERS) expectSkipped(run(trigger, /*clockOnly=*/true), Skip::TIME_SET);
  EXPECT_TRUE(fakes.joins.empty());
  EXPECT_EQ(fake::chipWrites, 1);
}

TEST_F(ClockStepTest, AChipNeverSyncedAsksEvenWithAPlausibleDate) {
  chip(true, CHIP_SET);
  answerIn(300);
  EXPECT_EQ(run(Trigger::SLEEP)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(fake::chipWritten, NETWORK_TIME);
}

TEST_F(ClockStepTest, AChipThatLostItsTimeIsSetAgain) {
  SETTINGS.clockHasBeenSynced = 1;
  chip(true, CHIP_UNSET);
  answerIn(300);
  EXPECT_EQ(run(Trigger::SLEEP)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(fake::chipWrites, 1);
  EXPECT_EQ(SETTINGS.saves, 0);
  expectSkipped((fake::startSyncCalls = 0, run(Trigger::SLEEP)), Skip::TIME_SET);
}

TEST_F(ClockStepTest, AFailedChipWriteIsTriedAgainByTheNextRun) {
  chip(true, CHIP_SET);
  fake::chipWriteFails = true;
  answerIn(300);
  EXPECT_EQ(run(Trigger::SLEEP)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(SETTINGS.clockHasBeenSynced, 0);
  fake::chipWriteFails = false;
  answerIn(300);
  EXPECT_EQ(run(Trigger::SLEEP)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(SETTINGS.clockHasBeenSynced, 1);
}

TEST_F(ClockStepTest, AManualSettingThatWaitsForItsCheckKeepsTheChipReading) {
  for (const uint8_t synced : {0, 1}) {  // a chip synced before counts as wrong too
    SetUp();
    SETTINGS.clockHasBeenSynced = synced;
    chip(true, CHIP_SET);
    uint32_t generation = 0;
    ASSERT_EQ(manualClock::store(CHIP_SET + 3600, generation), manualClock::Set::SET);
    ASSERT_FALSE(manualClock::chipSyncAllowed());
    answerIn(300);
    EXPECT_EQ(run(Trigger::SLEEP)[StepId::CLOCK].status, Status::DONE);
    EXPECT_EQ(fake::chipWrites, 0);
    EXPECT_EQ(SETTINGS.clockHasBeenSynced, synced);
  }
}

TEST_F(ClockStepTest, WithoutANetworkTheStepFails) {
  for (const auto result : {wifiJoin::Result::NO_NETWORK, wifiJoin::Result::FAILED}) {
    SetUp();
    fakes.joinResult = result;
    const auto report = run(Trigger::WAKE_SPLASH);
    EXPECT_EQ(report[StepId::CLOCK].status, Status::FAILED);
    EXPECT_EQ(report.outcome, Outcome::NO_WIFI);
    EXPECT_EQ(fakes.joins.size(), 1u);
    EXPECT_EQ(fakes.datings, 0);
    EXPECT_EQ(fake::startSyncCalls, 0);
  }
}

TEST_F(ClockStepTest, NoAnswerIsUnfinishedAndTheOtherStepsStillRun) {
  chip(true, CHIP_UNSET);
  for (const Trigger trigger : {Trigger::WAKE_SPLASH, Trigger::MANUAL}) {
    fakes = Fakes{};
    const unsigned long began = fake_arduino::ticks;
    const auto report = run(trigger);
    EXPECT_EQ(report[StepId::CLOCK].status, Status::UNFINISHED);
    EXPECT_EQ(report[StepId::STATS_UP].status, Status::DONE);
    EXPECT_EQ(report.outcome, Outcome::UNFINISHED);
    EXPECT_EQ(fake_arduino::ticks - began, networkTime::WAIT_MS);
    EXPECT_EQ(fakes.joins.size(), 1u);
  }
  EXPECT_EQ(fake::chipWrites, 0);
  EXPECT_EQ(SETTINGS.clockHasBeenSynced, 0);
}

TEST_F(ClockStepTest, TheLimitOfTheRunCutsTheWait) {
  auto context = syncProcess::contextFor(Trigger::WAKE_SPLASH, static_cast<uint32_t>(fake_arduino::ticks));
  syncProcess::Steps steps;
  steps.clock = clockStep::make(context);
  const unsigned long end = fake_arduino::ticks + context.limitMs;
  fake_arduino::ticks = end - 1000;
  EXPECT_EQ(syncProcess::run(context, steps)[StepId::CLOCK].status, Status::UNFINISHED);
  EXPECT_EQ(fake_arduino::ticks, end);
}

TEST_F(ClockStepTest, AStopEndsTheWaitAndTheRun) {
  for (const auto& [trigger, outcome] :
       {std::pair{Trigger::MANUAL, Outcome::CANCELLED}, std::pair{Trigger::WAKE_SPLASH, Outcome::STOPPED}}) {
    fakes = Fakes{};
    fakes.stopAt = fake_arduino::ticks + 200;
    const auto report = run(trigger);
    EXPECT_EQ(report[StepId::CLOCK].status, Status::UNFINISHED);
    EXPECT_EQ(report[StepId::STATS_UP].status, Status::UNFINISHED);
    EXPECT_EQ(report.outcome, outcome);
    EXPECT_LE(fake_arduino::ticks, fakes.stopAt + 50);
    EXPECT_EQ(fakes.statsRuns, 0);
  }
}

TEST_F(ClockStepTest, AutomaticSyncOffJoinsNoWifiForAnAutomaticTrigger) {
  credentialStore.savedSyncOnSleep = false;  // not loaded yet: the default in memory still says on
  for (const Trigger trigger : AUTOMATIC) {
    EXPECT_FALSE(automaticSync::allowsWifi(trigger));
    expectSkipped(run(trigger, /*clockOnly=*/true), Skip::NO_STEP);
  }
  EXPECT_TRUE(fakes.joins.empty());

  credentialStore.loads = 0;
  answerIn(300);
  EXPECT_EQ(run(Trigger::MANUAL, /*clockOnly=*/true)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(fakes.joins.size(), 1u);
  EXPECT_EQ(credentialStore.loads, 0);
}

TEST_F(ClockStepTest, AFileThatCannotBeReadCountsAsOffAndNoFileAsTheDefault) {
  credentialStore.readable = false;
  for (const Trigger trigger : AUTOMATIC) EXPECT_FALSE(automaticSync::allowsWifi(trigger));
  EXPECT_TRUE(automaticSync::allowsWifi(Trigger::MANUAL));

  Storage.remove(KOReaderCredentialStore::getFilePath());
  EXPECT_TRUE(automaticSync::allowsWifi(Trigger::SILENT_WAKE));
  credentialStore.syncOnSleep = false;  // the default of the other boards
  EXPECT_FALSE(automaticSync::allowsWifi(Trigger::SLEEP));
}

TEST_F(ClockStepTest, TheSessionLogAndTheCounterIdKeepTheirBytes) {
  Storage.mkdir("/.crosspoint");
  fake::add("/.crosspoint/reading_sessions.jsonl", "{\"doc\":\"a\"}\n");
  fake::add("/.crosspoint/reading_stats_upload.bin", "RSU1counter-id-bytes");
  const auto snapshot = [] {
    std::vector<std::pair<std::string, std::string>> all;
    for (const auto& file : fake::files) {
      if (file.first != syncAge::PATH) all.emplace_back(file.first, fake::contents(file.first));
    }
    return all;
  };
  const auto before = snapshot();
  chip(true, CHIP_UNSET);
  for (const Trigger trigger : ALL_TRIGGERS) {
    answerIn(300);
    run(trigger);
  }
  EXPECT_EQ(snapshot(), before);
}
