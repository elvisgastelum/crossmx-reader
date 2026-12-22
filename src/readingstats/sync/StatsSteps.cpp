#if CROSSMX_READING_STATS

#include "StatsSteps.h"

#include <Logging.h>

#include <cstdint>

#include "ProgressTitles.h"
#include "StatsUploader.h"
#include "StepLimit.h"
#include "readingstats/held/HeldSessions.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncRequest.h"
#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
#include <GfxRenderer.h>

#include "activities/RenderLock.h"
#endif

namespace {

using State = StatsPull::State;
using Outcome = StatsSyncClient::Outcome;
using syncProcess::Skip;
using syncProcess::Status;
using syncProcess::StepInput;
using syncProcess::StepResult;

#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
constexpr uint8_t NEEDS = syncProcess::NEED_WIFI | syncProcess::NEED_RENDERER;
#else
constexpr uint8_t NEEDS = syncProcess::NEED_WIFI;
#endif

StepResult resultOf(const State state) {
  switch (state) {
    case State::OK:
      return {Status::DONE};
    case State::NOT_SET_UP:
      return {Status::SKIPPED, Skip::NO_ACCOUNT};
    case State::UNSUPPORTED:
      return {Status::SKIPPED, Skip::UNSUPPORTED};
    case State::NO_SESSIONS:
      return {Status::SKIPPED, Skip::NOTHING_TO_DO};
    case State::NEVER_SYNCED:
    case State::SIGN_IN_FAILED:
    case State::FAILED:
      break;
  }
  return {Status::FAILED};
}

StepResult upload(SyncRequest& sync, statsSteps::Context& context) {
  context.offer = StatsPull::probe(sync);
  if (context.offer != State::OK) return resultOf(context.offer);

  // Not a failed step, as in StatsPull::refresh: the answer does not tell an error from a server that stores no
  // sessions, which would then fail in every run. Unsent sessions stay queued for the next up step.
  if (!readingSessionLog::upload(sync)) LOG_ERR("SYNC", "Reading session upload failed");
  // Before the snapshots are built: that can read the whole log, with the framebuffer lent.
  if (StepLimit::cut()) return {Status::UNFINISHED};
  StatsSyncClient client(sync, true, context.mode);
  const Outcome outcome = StatsUploader::upload(sync, client);
  LOG_INF("SYNC", "Statistics up: outcome=%d", static_cast<int>(outcome));
  if (outcome != Outcome::OK && StepLimit::cut()) return {Status::UNFINISHED};
  if (outcome == Outcome::UNSUPPORTED) return {Status::SKIPPED, Skip::UNSUPPORTED};
  return {outcome == Outcome::OK ? Status::DONE : Status::FAILED};
}

StepResult download(SyncRequest& sync, statsSteps::Context& context) {
  const State state = StatsPull::download(sync, context.mode, context.offer, StepLimit::cut);
  context.downloaded = state;
  LOG_INF("SYNC", "Statistics down: state=%d", static_cast<int>(state));
  // OK needs one section only, so the limit or the stop may have left out the others.
  if (state == State::OK && StepLimit::cut()) return {Status::UNFINISHED};
  // An extra: the statistics are stored already, so its outcome never changes the step's.
  if (state == State::OK) progressTitles::fetch(sync, context.mode, StepLimit::cut);
  return resultOf(state);
}

StepResult runStep(statsSteps::Context& context, const StepInput& input,
                   StepResult (*const work)(SyncRequest&, statsSteps::Context&)) {
  // Nothing to do is found out before the framebuffer is lent.
  const State gate = StatsPull::precheck();
  if (gate != State::OK) return resultOf(gate);

  const StepLimit limit(input);
#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
  RenderLock lock;
  GfxRenderer::FrameBufferLoan loan(*context.renderer);
#endif
  SyncRequest sync;
  const StepResult result = work(sync, context);
  return result.status == Status::FAILED && StepLimit::cut() ? StepResult{Status::UNFINISHED} : result;
}

StepResult runUp(void* const context, const StepInput& input) {
  return runStep(*static_cast<statsSteps::Context*>(context), input, upload);
}

StepResult runDown(void* const context, const StepInput& input) {
  return runStep(*static_cast<statsSteps::Context*>(context), input, download);
}

StepResult nothingToDo(void* const context, const StepInput&) {
  return resultOf(static_cast<statsSteps::Context*>(context)->gate);
}

syncProcess::Step stepFor(statsSteps::Context& context, const syncProcess::StepFn work) {
  context.gate = StatsPull::precheck();
  // The run may still date held sessions and append them to an empty log.
  const bool waitsForDating = context.gate == State::NO_SESSIONS && heldSessions::count() > 0;
  if (context.gate == State::OK || waitsForDating) return {work, &context, NEEDS};
  return {nothingToDo, &context, 0};
}

}  // namespace

syncProcess::Step statsSteps::up(Context& context) { return stepFor(context, runUp); }

syncProcess::Step statsSteps::down(Context& context) { return stepFor(context, runDown); }

#endif
