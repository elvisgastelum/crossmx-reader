#if CROSSMX_READING_STATS

#include "SplashSync.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <utility>

#include "ClockStep.h"
#include "StatsSteps.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/SyncAge.h"
#include "util/PluginEvents.h"

namespace {

using splashSync::Options;
using splashSync::Result;
using syncProcess::Status;
using syncProcess::StepId;
using Kind = wakeSync::Continuation::Kind;

// The user waits for it.
constexpr pluginevents::DrainLimits DRAIN_LIMITS{4, 5000};

struct Run {
  const Options& options;
  Result& result;
  syncProcess::Step clock;
  uint16_t announced = 0;  // plugin events queued by the dating
  bool stopped = false;
};

// Latches, as the process does: a short press may be seen by one poll only.
bool stopRequested(void* const context) {
  Run& run = *static_cast<Run*>(context);
  if (!run.stopped && run.options.stop) run.stopped = run.options.stop(run.options.stopContext);
  return run.stopped;
}

// A network without internet must leave time for a sync server at home.
syncProcess::StepResult waitForTime(void* const context, const syncProcess::StepInput& input) {
  const syncProcess::Step& clock = static_cast<const Run*>(context)->clock;
  syncProcess::StepInput shorter = input;
  shorter.limitMs = std::min(input.limitMs, splashRun::TIME_WAIT_MS);
  return clock.run(clock.context, shorter);
}

void onDated(void* const context, const dating::Result& result) {
  static_cast<Run*>(context)->announced = result.announced;
}

// The plugin events go last, without toasts: a host that does not answer can block a connect for 30 s.
void onStep(void* const context, const StepId step, const syncProcess::Report& report) {
  Run& run = *static_cast<Run*>(context);
  run.result.report = report;
  if (run.options.onStep) run.options.onStep(run.options.context, step, run.result);
  if (step != StepId::STATS_DOWN || report[step].status == Status::RUNNING || run.announced == 0) return;
  const uint32_t spent = static_cast<uint32_t>(millis()) - run.options.startedAt;
  // Otherwise they stay queued for the next drain.
  if (WiFi.status() != WL_CONNECTED || spent >= splashRun::LIMIT_MS || stopRequested(&run)) return;
  pluginevents::DrainLimits limits = DRAIN_LIMITS;
  limits.maxElapsedMs = std::min(limits.maxElapsedMs, splashRun::LIMIT_MS - spent);
  pluginevents::drain(nullptr, limits.maxAttempts, limits);
}

}  // namespace

bool splashSync::syncsBook(const std::string& bookPath) {
  return wakeSync::wanted(bookPath) && Storage.exists(bookPath.c_str());
}

void splashSync::run(const Options& options, Result& result) {
  constexpr auto TRIGGER = syncProcess::Trigger::WAKE_SPLASH;
  const bool withBook = syncsBook(options.bookPath);
  result = Result{};
  result.end = endOn(options.board);
  result.bookLineHidden = !withBook;

  Run run{options, result};
  auto context = syncProcess::contextFor(TRIGGER, options.startedAt);
  context.has = syncProcess::NEED_DISPLAY | syncProcess::NEED_RENDERER;
  if (withBook) context.has |= syncProcess::NEED_BOOK;
  context.stop = stopRequested;
  context.stopContext = &run;
  context.onStep = onStep;
  context.onDated = onDated;
  context.listenerContext = &run;

  auto stats = statsSteps::contextFor(TRIGGER, &options.renderer);
  wakeSync::BookStep book{options.renderer, options.bookPath, options.toBook};
  syncProcess::Steps steps;
  run.clock = clockStep::make(context);
  if (run.clock.run) steps.clock = {waitForTime, &run, run.clock.needs};
  steps.statsUp = statsSteps::up(stats);
  steps.book = wakeSync::bookStep(book);
  steps.statsDown = statsSteps::down(stats);

  result.report = syncProcess::run(context, steps);
  result.continuation = std::move(book.continuation);
  const auto& report = result.report;

  if (run.stopped) {
    if (result.continuation.kind == Kind::ASK) wakeSync::keepForLater(result.continuation);
  } else if (withBook && options.toBook && result.continuation.kind == Kind::NONE &&
             report[StepId::BOOK].status != Status::DONE) {
    // No limit: opening the book would do the same work.
    if (!wakeSync::applyKept(options.renderer, options.bookPath, /*canAsk=*/true, result.continuation)) {
      LOG_ERR("SPL", "Kept position not applied");
    }
  }

  // Again at the end: the run may have moved the clock by months or set the clock chip for the first time.
  syncAge::restart();
  LOG_INF("SPL", "Wake sync: outcome=%d clock=%d up=%d book=%d down=%d continuation=%d",
          static_cast<int>(report.outcome), static_cast<int>(report[StepId::CLOCK].status),
          static_cast<int>(report[StepId::STATS_UP].status), static_cast<int>(report[StepId::BOOK].status),
          static_cast<int>(report[StepId::STATS_DOWN].status), static_cast<int>(result.continuation.kind));
}

#endif
