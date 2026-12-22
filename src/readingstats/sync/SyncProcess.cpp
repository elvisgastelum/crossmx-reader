#if CROSSMX_READING_STATS

#include "SyncProcess.h"

#include <Arduino.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <iterator>
#include <optional>

#include "network/WifiPowerSaveGuard.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/ClockSyncRun.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/SyncAge.h"
#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/StepLog.h"

namespace syncProcess {

namespace {

constexpr char LOG_TAG[] = "SYNC";
constexpr uint32_t SLEEP_LIMIT_MS = 30000;

class Run {
 public:
  explicit Run(const Context& context) : context(context) {}

  Report all(const Steps& steps) {
    step(StepId::CLOCK, steps.clock);
    step(StepId::STATS_UP, steps.statsUp);
    step(StepId::BOOK, steps.book);
    step(StepId::STATS_DOWN, steps.statsDown);
    report.outcome = outcome();
    // The clock step follows its own rule in every run, so it is never the place to resume.
    for (size_t i = static_cast<size_t>(StepId::STATS_UP); i < STEP_COUNT; i++) {
      const Status status = report.steps[i].status;
      if (status != Status::UNFINISHED && status != Status::FAILED) continue;
      report.resumeAt = static_cast<StepId>(i);
      break;
    }
    // Power save comes back while the radio is still on.
    const bool online = powerSave.has_value();
    powerSave.reset();
    if (joinTried) clockSyncRun::radioOff();
    // Network time that came in after the clock step gave up is still queued in RTC memory.
    if (online) stepLog::save();
    if (synced()) syncAge::restart();
    LOG_INF(LOG_TAG, "Sync trigger %d outcome %d after %lu ms", static_cast<int>(context.trigger),
            static_cast<int>(report.outcome), static_cast<unsigned long>(elapsed()));
    return report;
  }

 private:
  const Context& context;
  Report report;
  std::optional<WifiPowerSaveGuard> powerSave;  // engaged once the network is up
  bool stopped = false;
  bool outOfTime = false;  // the join ran out of time
  bool joinTried = false;
  bool joinFailed = false;
  bool clockCalled = false;
  bool datingDone = false;

  // Latches: a button press may be seen by one poll only.
  bool stopRequested() {
    if (!stopped && context.stop) stopped = context.stop(context.stopContext);
    return stopped;
  }
  static bool stopThunk(void* self) { return static_cast<Run*>(self)->stopRequested(); }

  uint32_t elapsed() const { return static_cast<uint32_t>(millis() - context.startedAt); }

  // 0 = no limit, so a run with a limit never says less than 1.
  uint32_t timeLeft() const {
    if (context.limitMs == 0) return 0;
    const uint32_t spent = elapsed();
    return spent < context.limitMs ? context.limitMs - spent : 1;
  }

  bool interrupted() { return stopRequested() || outOfTime || (context.limitMs != 0 && elapsed() >= context.limitMs); }

  Skip skipReason(const StepId id, const Step& step) const {
    if (!step.run) return Skip::NO_STEP;
    if (id < context.startAt && id != StepId::CLOCK) return Skip::EARLIER_RUN;
    if ((step.needs & NEED_NO_TIME) && !asksForTime(context.clockChip, context.timeSet)) return Skip::TIME_SET;
    const uint8_t missing = step.needs & ~context.has;
    if (missing & NEED_DISPLAY) return Skip::NO_DISPLAY;
    if (missing & NEED_RENDERER) return Skip::NO_RENDERER;
    if (missing & NEED_BOOK) return Skip::NO_BOOK;
    return Skip::NONE;
  }

  void set(const StepId id, const StepResult result) {
    report.steps[static_cast<size_t>(id)] = result;
    if (context.onStep) context.onStep(context.listenerContext, id, report);
  }

  // Joins at most once. False when there is no network for the step.
  bool network() {
    if (powerSave) return true;
    if (joinFailed || outOfTime) return false;
    if (WiFi.status() != WL_CONNECTED) {
      joinTried = true;
      const wifiJoin::Result joined = wifiJoin::join(
          {.pick = context.pick, .logTag = LOG_TAG, .limitMs = timeLeft(), .stop = stopThunk, .stopContext = this});
      switch (joined) {
        case wifiJoin::Result::JOINED:
          break;
        case wifiJoin::Result::NO_NETWORK:
        case wifiJoin::Result::FAILED:
          joinFailed = true;
          return false;
        case wifiJoin::Result::STOPPED:
          stopped = true;
          return false;
        case wifiJoin::Result::TIME_LIMIT:
          outOfTime = true;
          return false;
      }
    }
    powerSave.emplace();
    return true;
  }

  // At most once per run. The clock step has already waited for the time; without it the wait happens here.
  void date() {
    if (datingDone) return;
    datingDone = true;
    if (!clockCalled && heldSessions::count() > 0 && networkTime::needed()) {
      const uint32_t left = timeLeft();
      const uint32_t waitMs = left == 0 ? networkTime::WAIT_MS : std::min(networkTime::WAIT_MS, left);
      networkTime::waitForNewStep(waitMs, stopThunk, this);
    }
    const dating::Result result = dating::dateAndPublish(context.datingPasses);
    if (context.onDated) context.onDated(context.listenerContext, result);
  }

  void step(const StepId id, const Step& step) {
    const Skip skip = skipReason(id, step);
    if (skip != Skip::NONE) return set(id, {Status::SKIPPED, skip});
    if (interrupted()) return set(id, {Status::UNFINISHED});
    set(id, {Status::RUNNING});

    if (step.needs & NEED_WIFI) {
      if (!network()) return set(id, {joinFailed ? Status::FAILED : Status::UNFINISHED});
      if (id != StepId::CLOCK) date();
    }
    if (interrupted()) return set(id, {Status::UNFINISHED});

    if (id == StepId::CLOCK) clockCalled = true;
    StepResult result = step.run(step.context, {timeLeft(), stopThunk, this});
    if (result.status == Status::PENDING || result.status == Status::RUNNING) result.status = Status::UNFINISHED;
    if (result.status != Status::SKIPPED) result.skip = Skip::NONE;
    // Right away, also past the limit or after a stop: a power cut in sleep would lose the new time.
    if (id == StepId::CLOCK && result.status == Status::DONE) date();
    // A stop during the last step counts too.
    stopRequested();
    set(id, result);
  }

  // Nothing is left for the next run, and something was done. A step that this run had no screen for is left.
  bool synced() const {
    for (const StepResult& step : report.steps) {
      if (step.skip == Skip::NO_DISPLAY || step.skip == Skip::NO_RENDERER) return false;
    }
    return report.outcome == Outcome::DONE && std::any_of(std::begin(report.steps), std::end(report.steps),
                                                          [](const auto& step) { return step.status == Status::DONE; });
  }

  Outcome outcome() const {
    if (stopped) return context.trigger == Trigger::MANUAL ? Outcome::CANCELLED : Outcome::STOPPED;
    if (joinFailed) return Outcome::NO_WIFI;
    Outcome worst = Outcome::DONE;
    for (const StepResult& step : report.steps) {
      if (step.status == Status::FAILED) return Outcome::FAILED;
      if (step.status == Status::UNFINISHED) worst = Outcome::UNFINISHED;
    }
    return worst;
  }
};

}  // namespace

Context contextFor(const Trigger trigger, const uint32_t startedAt) {
  switch (trigger) {
    case Trigger::SLEEP:
      return {trigger, wifiJoin::Pick::SCAN_IF_SEVERAL, startedAt, SLEEP_LIMIT_MS, dating::MAX_PASSES};
    case Trigger::WAKE_SPLASH:
      return {trigger, wifiJoin::Pick::SCAN_ALWAYS, startedAt, splashRun::LIMIT_MS, splashRun::DATING_PASSES};
    case Trigger::SILENT_WAKE:
      return {trigger, wifiJoin::Pick::SCAN_ALWAYS, startedAt, silentSync::RADIO_MS, splashRun::DATING_PASSES};
    case Trigger::MANUAL:
      break;
  }
  return {trigger, wifiJoin::Pick::LAST_THEN_OTHER, startedAt, 0, dating::MAX_PASSES};
}

Report run(const Context& context, const Steps& steps) { return Run(context).all(steps); }

}  // namespace syncProcess

#endif
