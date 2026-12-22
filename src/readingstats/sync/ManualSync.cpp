#if CROSSMX_READING_STATS

#include "ManualSync.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <WiFi.h>

#include "ClockStep.h"
#include "StatsSteps.h"
#include "StepLimit.h"
#include "util/PluginEvents.h"

namespace {

using syncProcess::Status;
using syncProcess::StepId;

// The user waits for it.
constexpr pluginevents::DrainLimits DRAIN_LIMITS{4, 5000};

struct Run {
  const manualSync::Options& options;
  uint16_t announced = 0;  // plugin events queued by the dating
};

bool cancelled(const manualSync::Options& options) { return options.stop && options.stop(options.stopContext); }

syncProcess::StepResult syncBook(void* const context, const syncProcess::StepInput& input) {
  const auto& options = static_cast<const Run*>(context)->options;
  const StepLimit limit(input);
  const syncProcess::StepResult result = options.book(options.context, input);
  // A request that was cut looks like a failed one.
  return input.stop(input.stopContext) ? syncProcess::StepResult{Status::UNFINISHED} : result;
}

void onDated(void* const context, const dating::Result& result) {
  static_cast<Run*>(context)->announced = result.announced;
}

// The plugin events go last, without toasts: a host that does not answer can block a connect for 30 s.
void onStep(void* const context, const StepId step, const syncProcess::Report& report) {
  const Run& run = *static_cast<const Run*>(context);
  if (run.options.onStep) run.options.onStep(run.options.context, step, report);
  if (step != StepId::STATS_DOWN || report[step].status == Status::RUNNING || run.announced == 0) return;
  if (WiFi.status() != WL_CONNECTED || cancelled(run.options)) return;  // they stay queued for the next drain
  pluginevents::drain(nullptr, DRAIN_LIMITS.maxAttempts, DRAIN_LIMITS);
}

manualSync::Outcome outcomeOf(const syncProcess::Outcome outcome) {
  switch (outcome) {
    case syncProcess::Outcome::DONE:
      return manualSync::Outcome::DONE;
    case syncProcess::Outcome::UNFINISHED:
      return manualSync::Outcome::UNFINISHED;
    case syncProcess::Outcome::FAILED:
      return manualSync::Outcome::FAILED;
    case syncProcess::Outcome::NO_WIFI:
      return manualSync::Outcome::NO_WIFI;
    case syncProcess::Outcome::STOPPED:
    case syncProcess::Outcome::CANCELLED:
      break;
  }
  return manualSync::Outcome::CANCELLED;
}

}  // namespace

manualSync::Result manualSync::run(const Options& options) {
  constexpr auto TRIGGER = syncProcess::Trigger::MANUAL;
  Result result;
  if (!KOREADER_STORE.hasCredentials()) {
    LOG_INF("SYNC", "Manual sync skipped: no account");
    return result;
  }

  Run run{options};
  auto context = syncProcess::contextFor(TRIGGER, static_cast<uint32_t>(millis()));
  context.has = syncProcess::NEED_DISPLAY | syncProcess::NEED_RENDERER;
  if (options.book) context.has |= syncProcess::NEED_BOOK;
  context.stop = options.stop;
  context.stopContext = options.stopContext;
  context.onStep = onStep;
  context.onDated = onDated;
  context.listenerContext = &run;

  auto stats = statsSteps::contextFor(TRIGGER, &options.renderer);
  syncProcess::Steps steps;
  steps.clock = clockStep::make(context);
  steps.statsUp = statsSteps::up(stats);
  steps.book = {syncBook, &run, syncProcess::NEED_WIFI | syncProcess::NEED_BOOK};
  steps.statsDown = statsSteps::down(stats);

  result.report = syncProcess::run(context, steps);
  result.outcome = outcomeOf(result.report.outcome);
  result.downloaded = stats.downloaded;
  const auto& report = result.report;
  LOG_INF("SYNC", "Manual sync: outcome=%d clock=%d up=%d book=%d down=%d", static_cast<int>(result.outcome),
          static_cast<int>(report[StepId::CLOCK].status), static_cast<int>(report[StepId::STATS_UP].status),
          static_cast<int>(report[StepId::BOOK].status), static_cast<int>(report[StepId::STATS_DOWN].status));
  return result;
}

#endif
