// The rules of one sync run: the order of the steps, the time limit, the stop, the one Wi-Fi join and the one dating.
// Only SyncProcess.cpp is real; everything it calls is recorded here.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/ClockSyncRun.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/SyncAge.h"
#include "readingstats/sync/SyncProcess.h"
#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/StepLog.h"

namespace {

using syncProcess::Outcome;
using syncProcess::Skip;
using syncProcess::Status;
using syncProcess::StepId;
using syncProcess::Trigger;

constexpr uint32_t START = 100000;
constexpr Trigger ALL_TRIGGERS[] = {Trigger::SLEEP, Trigger::WAKE_SPLASH, Trigger::SILENT_WAKE, Trigger::MANUAL};

struct Fakes {
  std::vector<std::string> events;
  std::vector<wifiJoin::Options> joins;
  wifiJoin::Result joinResult = wifiJoin::Result::JOINED;
  uint32_t joinMs = 0;
  std::vector<size_t> datings;
  dating::Result dated;
  size_t held = 0;
  bool timeNeeded = false;
  std::vector<uint32_t> waits;
  int ageRestarts = 0;
} fakes;

}  // namespace

namespace wifiJoin {
Result join(const Options& options) {
  fakes.events.emplace_back("join");
  fakes.joins.push_back(options);
  fake_arduino::ticks += fakes.joinMs;
  return fakes.joinResult;
}
}  // namespace wifiJoin

namespace clockSyncRun {
void radioOff() { fakes.events.emplace_back("radioOff"); }
}  // namespace clockSyncRun

namespace syncAge {
void restart() { fakes.ageRestarts++; }
}  // namespace syncAge

namespace dating {
Result dateAndPublish(const size_t maxPasses, uint16_t) {
  fakes.events.emplace_back("date");
  fakes.datings.push_back(maxPasses);
  return fakes.dated;
}
}  // namespace dating

namespace heldSessions {
size_t count() { return fakes.held; }
}  // namespace heldSessions

namespace networkTime {
bool needed() { return fakes.timeNeeded; }
Wait waitForNewStep(const uint32_t timeoutMs, const StopFn stop, void*) {
  EXPECT_NE(stop, nullptr);
  fakes.events.emplace_back("wait");
  fakes.waits.push_back(timeoutMs);
  return Wait::TIMED_OUT;
}
}  // namespace networkTime

namespace stepLog {
bool save() {
  fakes.events.emplace_back("save");
  return true;
}
}  // namespace stepLog

namespace {

// A step that records its call, takes `ms` and returns `result`.
struct FakeStep {
  const char* name;
  syncProcess::StepResult result{Status::DONE};
  uint32_t ms = 0;
  bool* raise = nullptr;  // sets the caller's stop flag while it runs
  bool pollStop = false;  // polls input.stop twice while it runs
  std::vector<uint32_t> limits{};
  std::vector<bool> stopSeen{};

  static syncProcess::StepResult run(void* context, const syncProcess::StepInput& input) {
    auto* self = static_cast<FakeStep*>(context);
    fakes.events.emplace_back(self->name);
    self->limits.push_back(input.limitMs);
    fake_arduino::ticks += self->ms;
    if (self->raise) *self->raise = true;
    if (self->pollStop) {
      self->stopSeen.push_back(input.stop(input.stopContext));
      self->stopSeen.push_back(input.stop(input.stopContext));
    }
    return self->result;
  }
};

bool flagStop(void* context) { return *static_cast<bool*>(context); }

// True for one poll only, like a button press: poll number `*context`.
bool onceStop(void* context) { return --*static_cast<int*>(context) == 0; }

class SyncProcessTest : public ::testing::Test {
 protected:
  FakeStep clock{"clock"};
  FakeStep statsUp{"statsUp"};
  FakeStep book{"book"};
  FakeStep statsDown{"statsDown"};
  syncProcess::Steps steps;
  bool stopFlag = false;

  void SetUp() override {
    fakes = Fakes{};
    fake_wifi::reset();
    fake_arduino::ticks = START;
    fake_arduino::onDelay = nullptr;
    fake_ps::mode = WIFI_PS_MIN_MODEM;
    fake_ps::onSet = [](const wifi_ps_type_t mode) {
      fakes.events.emplace_back(mode == WIFI_PS_NONE ? "ps:off" : "ps:on");
    };
    steps.clock = {FakeStep::run, &clock, syncProcess::NEED_WIFI | syncProcess::NEED_NO_TIME};
    steps.statsUp = {FakeStep::run, &statsUp, syncProcess::NEED_WIFI};
    steps.book = {FakeStep::run, &book, syncProcess::NEED_WIFI};
    steps.statsDown = {FakeStep::run, &statsDown, syncProcess::NEED_WIFI};
  }

  syncProcess::Context context(const Trigger trigger) {
    auto made = syncProcess::contextFor(trigger, static_cast<uint32_t>(fake_arduino::ticks));
    made.stop = flagStop;
    made.stopContext = &stopFlag;
    return made;
  }

  syncProcess::Report run(const Trigger trigger = Trigger::WAKE_SPLASH) {
    return syncProcess::run(context(trigger), steps);
  }

  static std::vector<std::string> events() { return fakes.events; }
  static std::vector<std::string> calls() {
    std::vector<std::string> picked;
    for (const auto& event : fakes.events) {
      if (event.rfind("ps:", 0) != 0) picked.push_back(event);
    }
    return picked;
  }
  static void wifiIsUp() {
    fake_wifi::joining = true;
    fake_wifi::joiningSsid = "A";
    fake_wifi::joinAfter["A"] = 0;
  }
};

using Names = std::vector<std::string>;
const Names FULL_RUN{"join", "clock", "date", "statsUp", "book", "statsDown", "radioOff", "save"};

void expectStatuses(const syncProcess::Report& report, const Status clock, const Status statsUp, const Status book,
                    const Status statsDown) {
  EXPECT_EQ(report[StepId::CLOCK].status, clock);
  EXPECT_EQ(report[StepId::STATS_UP].status, statsUp);
  EXPECT_EQ(report[StepId::BOOK].status, book);
  EXPECT_EQ(report[StepId::STATS_DOWN].status, statsDown);
}

}  // namespace

TEST_F(SyncProcessTest, EveryTriggerRunsTheStepsInOrderWithOneJoinOneDatingAndItsOwnContext) {
  struct Case {
    Trigger trigger;
    wifiJoin::Pick pick;
    uint32_t limit;
    size_t passes;
  };
  for (const Case& c :
       {Case{Trigger::SLEEP, wifiJoin::Pick::SCAN_IF_SEVERAL, 30000, dating::MAX_PASSES},
        Case{Trigger::WAKE_SPLASH, wifiJoin::Pick::SCAN_ALWAYS, splashRun::LIMIT_MS, splashRun::DATING_PASSES},
        Case{Trigger::SILENT_WAKE, wifiJoin::Pick::SCAN_ALWAYS, silentSync::RADIO_MS, splashRun::DATING_PASSES},
        Case{Trigger::MANUAL, wifiJoin::Pick::LAST_THEN_OTHER, 0, dating::MAX_PASSES}}) {
    SCOPED_TRACE(static_cast<int>(c.trigger));
    SetUp();
    const auto report = run(c.trigger);

    EXPECT_EQ(events(),
              (Names{"join", "ps:off", "clock", "date", "statsUp", "book", "statsDown", "ps:on", "radioOff", "save"}));
    ASSERT_EQ(fakes.joins.size(), 1u);
    EXPECT_EQ(fakes.joins[0].pick, c.pick);
    EXPECT_EQ(fakes.joins[0].limitMs, c.limit);
    EXPECT_NE(fakes.joins[0].stop, nullptr);
    EXPECT_STREQ(fakes.joins[0].logTag, "SYNC");
    EXPECT_EQ(fakes.datings, (std::vector<size_t>{c.passes}));
    EXPECT_TRUE(fakes.waits.empty());
    EXPECT_EQ(report.outcome, Outcome::DONE);
    EXPECT_EQ(report.resumeAt, StepId::CLOCK);
    expectStatuses(report, Status::DONE, Status::DONE, Status::DONE, Status::DONE);
    clock.limits.clear();
  }
}

TEST_F(SyncProcessTest, NoStepStartsAtTheLimitAndTheNextRunCarriesOn) {
  struct Case {
    Trigger trigger;
    uint32_t limit;
  };
  for (const Case& c :
       {Case{Trigger::WAKE_SPLASH, 20000}, Case{Trigger::SILENT_WAKE, 28000}, Case{Trigger::SLEEP, 30000}}) {
    SCOPED_TRACE(c.limit);
    SetUp();
    statsUp.ms = c.limit - 1;
    auto report = run(c.trigger);
    expectStatuses(report, Status::DONE, Status::DONE, Status::DONE, Status::DONE);

    SetUp();
    statsUp.ms = c.limit;
    report = run(c.trigger);
    expectStatuses(report, Status::DONE, Status::DONE, Status::UNFINISHED, Status::UNFINISHED);
    EXPECT_EQ(report.outcome, Outcome::UNFINISHED);
    EXPECT_EQ(report.resumeAt, StepId::BOOK);
    EXPECT_EQ(calls(), (Names{"join", "clock", "date", "statsUp", "radioOff", "save"}));

    SetUp();
    auto next = context(c.trigger);
    next.startAt = report.resumeAt;
    const auto second = syncProcess::run(next, steps);
    EXPECT_EQ(calls(), (Names{"join", "clock", "date", "book", "statsDown", "radioOff", "save"}));
    EXPECT_EQ(second[StepId::STATS_UP].status, Status::SKIPPED);
    EXPECT_EQ(second[StepId::STATS_UP].skip, Skip::EARLIER_RUN);
    EXPECT_EQ(second.outcome, Outcome::DONE);
  }
}

TEST_F(SyncProcessTest, AFailedStepBeforeACutOneIsTriedAgainByTheNextRun) {
  statsUp.result = {Status::FAILED};
  book.ms = splashRun::LIMIT_MS;
  const auto report = run();
  expectStatuses(report, Status::DONE, Status::FAILED, Status::DONE, Status::UNFINISHED);
  EXPECT_EQ(report.resumeAt, StepId::STATS_UP);
}

TEST_F(SyncProcessTest, ACutClockStepDoesNotMoveThePlaceToResume) {
  fakes.joinResult = wifiJoin::Result::TIME_LIMIT;
  auto made = context(Trigger::WAKE_SPLASH);
  made.startAt = StepId::BOOK;
  const auto report = syncProcess::run(made, steps);
  expectStatuses(report, Status::UNFINISHED, Status::SKIPPED, Status::UNFINISHED, Status::UNFINISHED);
  EXPECT_EQ(report.resumeAt, StepId::BOOK);
}

TEST_F(SyncProcessTest, AManualRunHasNoLimit) {
  clock.ms = 11 * 60 * 1000;
  const auto report = run(Trigger::MANUAL);
  EXPECT_EQ(report.outcome, Outcome::DONE);
  EXPECT_EQ(statsUp.limits, (std::vector<uint32_t>{0}));
}

TEST_F(SyncProcessTest, TheJoinAndEachStepGetTheTimeLeftCountedFromStartedAt) {
  auto early = context(Trigger::WAKE_SPLASH);
  fake_arduino::ticks = START + 5000;
  fakes.joinMs = 1000;
  clock.ms = 2000;
  statsUp.ms = 12000;
  const auto report = syncProcess::run(early, steps);

  EXPECT_EQ(fakes.joins[0].limitMs, 15000u);
  EXPECT_EQ(clock.limits, (std::vector<uint32_t>{14000}));
  EXPECT_EQ(statsUp.limits, (std::vector<uint32_t>{12000}));
  expectStatuses(report, Status::DONE, Status::DONE, Status::UNFINISHED, Status::UNFINISHED);
}

TEST_F(SyncProcessTest, TheLimitHoldsAcrossAMillisWrap) {
  fake_arduino::ticks = 0xFFFFF000u;
  clock.ms = 10000;
  statsUp.ms = 10000;
  const auto report = run();
  EXPECT_EQ(statsUp.limits, (std::vector<uint32_t>{10000}));
  expectStatuses(report, Status::DONE, Status::DONE, Status::UNFINISHED, Status::UNFINISHED);
}

TEST_F(SyncProcessTest, AStopDuringAStepEndsTheRunAndOnlyAManualRunIsCancelled) {
  for (const Trigger trigger : ALL_TRIGGERS) {
    for (FakeStep* during : {&statsUp, &statsDown}) {
      SCOPED_TRACE(during->name);
      SetUp();
      stopFlag = false;
      statsUp.raise = nullptr;
      statsDown.raise = nullptr;
      during->raise = &stopFlag;
      const auto report = run(trigger);

      EXPECT_EQ(report.outcome, trigger == Trigger::MANUAL ? Outcome::CANCELLED : Outcome::STOPPED);
      EXPECT_EQ(events().back(), "save");
      if (during == &statsUp) {
        expectStatuses(report, Status::DONE, Status::DONE, Status::UNFINISHED, Status::UNFINISHED);
        EXPECT_EQ(calls(), (Names{"join", "clock", "date", "statsUp", "radioOff", "save"}));
      }
    }
  }
}

TEST_F(SyncProcessTest, AStopSeenOnceInsideAStepStillEndsTheRun) {
  auto made = context(Trigger::WAKE_SPLASH);
  // True for the first poll made while statsUp runs, false for every other one.
  statsUp.pollStop = true;
  bool pressed = false;
  made.stop = [](void* context) {
    bool& seen = *static_cast<bool*>(context);
    if (seen || fakes.events.empty() || fakes.events.back() != "statsUp") return false;
    seen = true;
    return true;
  };
  made.stopContext = &pressed;
  const auto report = syncProcess::run(made, steps);

  EXPECT_EQ(statsUp.stopSeen, (std::vector<bool>{true, true}));
  EXPECT_EQ(report.outcome, Outcome::STOPPED);
  expectStatuses(report, Status::DONE, Status::DONE, Status::UNFINISHED, Status::UNFINISHED);
}

TEST_F(SyncProcessTest, AStopSeenBeforeTheFirstStepRunsNothing) {
  int polls = 1;
  auto made = context(Trigger::MANUAL);
  made.stop = onceStop;
  made.stopContext = &polls;
  const auto report = syncProcess::run(made, steps);
  EXPECT_TRUE(events().empty());
  EXPECT_EQ(report.outcome, Outcome::CANCELLED);
  expectStatuses(report, Status::UNFINISHED, Status::UNFINISHED, Status::UNFINISHED, Status::UNFINISHED);
  EXPECT_EQ(report.resumeAt, StepId::STATS_UP);
}

TEST_F(SyncProcessTest, TheClockStepRunsWithoutAChipOrWhileTheChipIsNotSet) {
  for (const bool chip : {false, true}) {
    for (const bool set : {false, true}) {
      SCOPED_TRACE(std::to_string(chip) + std::to_string(set));
      SetUp();
      auto made = context(Trigger::WAKE_SPLASH);
      made.clockChip = chip;
      made.timeSet = set;
      const auto report = syncProcess::run(made, steps);
      const bool asks = !chip || !set;
      EXPECT_EQ(report[StepId::CLOCK].status, asks ? Status::DONE : Status::SKIPPED);
      EXPECT_EQ(report[StepId::CLOCK].skip, asks ? Skip::NONE : Skip::TIME_SET);
      EXPECT_EQ(report.outcome, Outcome::DONE);
    }
  }
}

TEST_F(SyncProcessTest, ASetChipWithOnlyTheClockStepOnWifiNeverJoins) {
  steps = {};
  steps.clock = {FakeStep::run, &clock, syncProcess::NEED_WIFI | syncProcess::NEED_NO_TIME};
  auto made = context(Trigger::WAKE_SPLASH);
  made.clockChip = true;
  made.timeSet = true;
  const auto report = syncProcess::run(made, steps);
  EXPECT_TRUE(events().empty());
  EXPECT_EQ(report[StepId::STATS_UP].skip, Skip::NO_STEP);
  EXPECT_EQ(report[StepId::BOOK].status, Status::SKIPPED);
  EXPECT_EQ(report.outcome, Outcome::DONE);
}

TEST_F(SyncProcessTest, AStepThatMissesWhatItNeedsIsSkippedAndTheOthersRun) {
  struct Case {
    uint8_t need;
    Skip skip;
  };
  for (const Case& c :
       {Case{syncProcess::NEED_RENDERER, Skip::NO_RENDERER}, Case{syncProcess::NEED_DISPLAY, Skip::NO_DISPLAY},
        Case{syncProcess::NEED_BOOK, Skip::NO_BOOK}}) {
    SCOPED_TRACE(static_cast<int>(c.skip));
    SetUp();
    steps.book.needs = syncProcess::NEED_WIFI | c.need;
    const auto skipped = run(Trigger::SILENT_WAKE);
    EXPECT_EQ(skipped[StepId::BOOK].status, Status::SKIPPED);
    EXPECT_EQ(skipped[StepId::BOOK].skip, c.skip);
    EXPECT_EQ(skipped.outcome, Outcome::DONE);
    EXPECT_EQ(calls(), (Names{"join", "clock", "date", "statsUp", "statsDown", "radioOff", "save"}));

    SetUp();
    steps.book.needs = syncProcess::NEED_WIFI | c.need;
    auto made = context(Trigger::SILENT_WAKE);
    made.has = c.need;
    syncProcess::run(made, steps);
    EXPECT_EQ(calls(), FULL_RUN);
  }
}

TEST_F(SyncProcessTest, WifiThatIsAlreadyUpIsUsedAndLeftOn) {
  wifiIsUp();
  run();
  EXPECT_EQ(events(), (Names{"ps:off", "clock", "date", "statsUp", "book", "statsDown", "ps:on", "save"}));
  EXPECT_EQ(fake_wifi::touches, 0);
}

TEST_F(SyncProcessTest, AFailedJoinFailsEveryWifiStepWithoutASecondTry) {
  for (const auto result : {wifiJoin::Result::NO_NETWORK, wifiJoin::Result::FAILED}) {
    SetUp();
    fakes.joinResult = result;
    fakes.held = 1;
    fakes.timeNeeded = true;
    steps.book.needs = 0;
    const auto report = run();
    EXPECT_EQ(events(), (Names{"join", "book", "radioOff"}));
    expectStatuses(report, Status::FAILED, Status::FAILED, Status::DONE, Status::FAILED);
    EXPECT_EQ(report.outcome, Outcome::NO_WIFI);
  }
}

TEST_F(SyncProcessTest, AJoinCutByTheLimitOrTheStopLeavesEveryStepForTheNextRun) {
  for (const auto result : {wifiJoin::Result::TIME_LIMIT, wifiJoin::Result::STOPPED}) {
    SetUp();
    fakes.joinResult = result;
    fakes.joinMs = splashRun::LIMIT_MS - 1;
    steps.book.needs = 0;
    const auto report = run();
    EXPECT_EQ(events(), (Names{"join", "radioOff"}));
    expectStatuses(report, Status::UNFINISHED, Status::UNFINISHED, Status::UNFINISHED, Status::UNFINISHED);
    EXPECT_EQ(report.outcome, result == wifiJoin::Result::STOPPED ? Outcome::STOPPED : Outcome::UNFINISHED);
  }
}

TEST_F(SyncProcessTest, WithoutAClockStepTheDatingWaitsOnceForTheTime) {
  fakes.held = 2;
  fakes.timeNeeded = true;
  auto made = context(Trigger::WAKE_SPLASH);
  made.clockChip = true;
  made.timeSet = true;
  syncProcess::run(made, steps);
  EXPECT_EQ(calls(), (Names{"join", "wait", "date", "statsUp", "book", "statsDown", "radioOff", "save"}));
  EXPECT_EQ(fakes.waits, (std::vector<uint32_t>{networkTime::WAIT_MS}));

  SetUp();
  fakes.held = 2;
  fakes.timeNeeded = true;
  fakes.joinMs = splashRun::LIMIT_MS - 3000;
  made = context(Trigger::WAKE_SPLASH);
  made.clockChip = true;
  made.timeSet = true;
  syncProcess::run(made, steps);
  EXPECT_EQ(fakes.waits, (std::vector<uint32_t>{3000}));

  for (const bool held : {false, true}) {
    SetUp();
    fakes.held = held ? 1 : 0;
    fakes.timeNeeded = !held;
    steps.clock.run = nullptr;
    run();
    EXPECT_TRUE(fakes.waits.empty());
    EXPECT_EQ(fakes.datings.size(), 1u);
  }
}

TEST_F(SyncProcessTest, AClockStepWithoutSuccessIsNotWaitedForAgain) {
  fakes.held = 1;
  fakes.timeNeeded = true;
  clock.result = {Status::FAILED};
  const auto report = run();
  EXPECT_EQ(calls(), FULL_RUN);
  EXPECT_EQ(report.outcome, Outcome::FAILED);
  expectStatuses(report, Status::FAILED, Status::DONE, Status::DONE, Status::DONE);
}

TEST_F(SyncProcessTest, AClockStepThatEndsPastTheLimitIsStillDatedAndReported) {
  clock.ms = splashRun::LIMIT_MS + 500;
  fakes.dated.published = 3;
  auto made = context(Trigger::WAKE_SPLASH);
  uint16_t published = 0;
  made.listenerContext = &published;
  made.onDated = [](void* context, const dating::Result& result) {
    fakes.events.emplace_back("onDated");
    *static_cast<uint16_t*>(context) = result.published;
  };
  const auto report = syncProcess::run(made, steps);
  EXPECT_EQ(calls(), (Names{"join", "clock", "date", "onDated", "radioOff", "save"}));
  EXPECT_EQ(published, 3);
  EXPECT_EQ(report.resumeAt, StepId::STATS_UP);
}

TEST_F(SyncProcessTest, OnlyARunThatLeavesNothingAndDidSomethingRestartsTheSyncAge) {
  run(Trigger::MANUAL);
  EXPECT_EQ(fakes.ageRestarts, 1);

  book.result = {Status::SKIPPED, Skip::NO_ACCOUNT};
  run(Trigger::SLEEP);
  EXPECT_EQ(fakes.ageRestarts, 2);

  for (const Status status : {Status::FAILED, Status::UNFINISHED}) {
    book.result = {status};
    run(Trigger::SLEEP);
  }
  book.result = {Status::DONE};
  for (const uint8_t need : {syncProcess::NEED_DISPLAY, syncProcess::NEED_RENDERER}) {
    steps.book.needs = syncProcess::NEED_WIFI | need;
    run(Trigger::SILENT_WAKE);
  }
  steps.book.needs = syncProcess::NEED_WIFI;
  fakes.joinResult = wifiJoin::Result::NO_NETWORK;
  run(Trigger::SLEEP);
  fakes.joinResult = wifiJoin::Result::JOINED;
  for (FakeStep* step : {&clock, &statsUp, &book, &statsDown}) step->result = {Status::SKIPPED, Skip::NOTHING_TO_DO};
  run(Trigger::SLEEP);
  EXPECT_EQ(fakes.ageRestarts, 2);
}

TEST_F(SyncProcessTest, SkippedStepsKeepTheRunDoneAndUnfinishedResultsDoNotEndIt) {
  book.result = {Status::SKIPPED, Skip::UNSUPPORTED};
  statsDown.result = {Status::SKIPPED, Skip::NOTHING_TO_DO};
  auto report = run();
  EXPECT_EQ(report.outcome, Outcome::DONE);
  EXPECT_EQ(report[StepId::BOOK].skip, Skip::UNSUPPORTED);

  SetUp();
  statsUp.result = {Status::RUNNING, Skip::NO_ACCOUNT};
  book.result = {Status::PENDING};
  statsDown.result = {Status::DONE};
  report = run();
  expectStatuses(report, Status::DONE, Status::UNFINISHED, Status::UNFINISHED, Status::DONE);
  EXPECT_EQ(report[StepId::STATS_UP].skip, Skip::NONE);
  EXPECT_EQ(report.outcome, Outcome::UNFINISHED);
  EXPECT_EQ(report.resumeAt, StepId::STATS_UP);
}

// The X4 has no clock chip, so it would ask for the time in every run. With the setting off it does not.
TEST(SyncProcessRules, AutomaticSyncOffMeansNoWifiForAnyAutomaticTriggerAlsoForTheTimeOfAnX4) {
  ASSERT_TRUE(syncProcess::asksForTime(/*clockChip=*/false, /*timeSet=*/false));
  for (const Trigger trigger : {Trigger::SLEEP, Trigger::WAKE_SPLASH, Trigger::SILENT_WAKE}) {
    SCOPED_TRACE(static_cast<int>(trigger));
    EXPECT_FALSE(syncProcess::settingAllowsWifi(trigger, /*automaticSync=*/false));
    EXPECT_TRUE(syncProcess::settingAllowsWifi(trigger, /*automaticSync=*/true));
  }
  EXPECT_TRUE(syncProcess::settingAllowsWifi(Trigger::MANUAL, /*automaticSync=*/false));
  EXPECT_TRUE(syncProcess::settingAllowsWifi(Trigger::MANUAL, /*automaticSync=*/true));
}

TEST_F(SyncProcessTest, TheListenerHearsEveryChangeOfAStep) {
  std::vector<std::pair<StepId, Status>> seen;
  steps.book.run = nullptr;
  auto made = context(Trigger::MANUAL);
  made.listenerContext = &seen;
  made.onStep = [](void* context, const StepId step, const syncProcess::Report& report) {
    static_cast<std::vector<std::pair<StepId, Status>>*>(context)->emplace_back(step, report[step].status);
  };
  syncProcess::run(made, steps);
  EXPECT_EQ(seen, (std::vector<std::pair<StepId, Status>>{{StepId::CLOCK, Status::RUNNING},
                                                          {StepId::CLOCK, Status::DONE},
                                                          {StepId::STATS_UP, Status::RUNNING},
                                                          {StepId::STATS_UP, Status::DONE},
                                                          {StepId::BOOK, Status::SKIPPED},
                                                          {StepId::STATS_DOWN, Status::RUNNING},
                                                          {StepId::STATS_DOWN, Status::DONE}}));
}
