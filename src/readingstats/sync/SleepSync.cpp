#if CROSSMX_READING_STATS

#include "SleepSync.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <Logging.h>
#include <SyncDeadline.h>
#include <WiFi.h>

#include <algorithm>

#include "AutomaticSync.h"
#include "ClockStep.h"
#include "StatsSteps.h"
#include "activities/RenderLock.h"
#include "network/WifiJoin.h"
#include "sync/SyncEngine.h"

namespace {

using syncProcess::Status;
using syncProcess::StepId;

syncProcess::StepResult syncBook(void* const context, const syncProcess::StepInput& input) {
  auto& renderer = *static_cast<GfxRenderer*>(context);
  const uint32_t startedAt = static_cast<uint32_t>(millis());
  // From the start of the step: reading the book counts too.
  std::optional<SyncDeadline> deadline;
  if (input.limitMs != 0) deadline.emplace(millis, input.limitMs);

  {
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(renderer);
    if (!syncEngine::prepareSleepSync()) return {Status::FAILED};
  }
  bool synced = false;
  {
    // Other boards run the network without the render lock, as the manual sync does.
#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(renderer);
#endif
    synced = syncEngine::syncOnSleep();
  }
  // A request that was cut looks like a failed one, and unsent bookmarks and sessions are only logged.
  const bool outOfTime = input.limitMs != 0 && static_cast<uint32_t>(millis()) - startedAt >= input.limitMs;
  if (outOfTime || input.stop(input.stopContext)) return {Status::UNFINISHED};
  return {synced ? Status::DONE : Status::FAILED};
}

struct Listener {
  const syncProcess::Context& run;
  const pluginevents::DrainLimits& drain;
  uint16_t published = 0;
  uint16_t announced = 0;
};

void onDated(void* const context, const dating::Result& result) {
  auto& listener = *static_cast<Listener*>(context);
  listener.published = result.published;
  listener.announced = result.announced;
}

// The drain of this sleep ran before the dating, so the events of the sessions just dated go now, without toasts. After
// the last step, while Wi-Fi is still up: a plugin host that does not answer can block a connect for 30 s, and before
// the steps that would cost the whole sync.
void onStep(void* const context, const StepId step, const syncProcess::Report& report) {
  const auto& listener = *static_cast<const Listener*>(context);
  if (step != StepId::STATS_DOWN || report[step].status == Status::RUNNING) return;
  if (listener.announced == 0 || WiFi.status() != WL_CONNECTED) return;
  const uint32_t spent = static_cast<uint32_t>(millis()) - listener.run.startedAt;
  if (spent >= listener.run.limitMs) return;  // they stay queued for the next drain
  pluginevents::DrainLimits limits = listener.drain;
  limits.maxElapsedMs = std::min(limits.maxElapsedMs, listener.run.limitMs - spent);
  pluginevents::drain(nullptr, limits.maxAttempts, limits);
}

// The rules of joinWifiForSleep() in src/main.cpp, which joins for the plugin events; keep both in step.
bool mayJoin(const bool joinFailed) {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (joinFailed) {
    LOG_INF("SLP", "Sync on sleep skipped: no WiFi in this sleep");
    return false;
  }
  uint16_t battery = 0;
  const bool known = powerManager.readBatteryPercentage(battery);
  if (!known) LOG_INF("SLP", "Battery level unreadable; joining WiFi anyway");
  if (wifiJoin::sleepBatteryAllows(known, battery)) return true;
  LOG_INF("SLP", "Sync on sleep skipped: battery %u%% is low", battery);
  return false;
}

}  // namespace

sleepSync::Result sleepSync::run(GfxRenderer& renderer, const bool joinFailed, const pluginevents::DrainLimits& drain) {
  constexpr auto TRIGGER = syncProcess::Trigger::SLEEP;
  Result result;
  if (!automaticSync::allowsWifi(TRIGGER)) {
    LOG_INF("SLP", "Sync on sleep skipped: Automatic Sync is off");
    return result;
  }
  if (!mayJoin(joinFailed)) return result;

  auto context = syncProcess::contextFor(TRIGGER, static_cast<uint32_t>(millis()));
  context.has = syncProcess::NEED_RENDERER;
  if (syncEngine::sleepSyncPending()) context.has |= syncProcess::NEED_BOOK;
  Listener listener{context, drain};
  context.onDated = onDated;
  context.onStep = onStep;
  context.listenerContext = &listener;

  auto stats = statsSteps::contextFor(TRIGGER, &renderer);
  syncProcess::Steps steps;
  steps.clock = clockStep::make(context);
  steps.statsUp = statsSteps::up(stats);
  steps.book = {syncBook, &renderer, syncProcess::NEED_WIFI | syncProcess::NEED_RENDERER | syncProcess::NEED_BOOK};
  steps.statsDown = statsSteps::down(stats);

  result.report = syncProcess::run(context, steps);
  result.dated = listener.published;
  const auto& report = *result.report;
  LOG_INF("SLP", "Sync on sleep: clock=%d up=%d book=%d down=%d next=%d dated=%u",
          static_cast<int>(report[StepId::CLOCK].status), static_cast<int>(report[StepId::STATS_UP].status),
          static_cast<int>(report[StepId::BOOK].status), static_cast<int>(report[StepId::STATS_DOWN].status),
          static_cast<int>(report.resumeAt), result.dated);
  return result;
}

#endif
