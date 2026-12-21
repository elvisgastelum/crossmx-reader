#if CROSSMX_READING_STATS

#include "UploadDating.h"

#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/TimeSource.h"

namespace dating {

namespace {
bool backgroundRequested = false;
uint32_t handledGeneration = UINT32_MAX;  // the step generation the background pass last finished for
bool retryArmed = false;
uint32_t retryAt = 0;
uint16_t announcedInRun = 0;  // plugin events queued by the background passes of the backlog being worked off

void tell(const NoticeFn notice, void* const context, const Notice what) {
  if (notice != nullptr) notice(context, what);
}
}  // namespace

Upload dateBeforeUpload(const NoticeFn notice, void* const context) {
  Upload out;
  if (heldSessions::count() == 0) return out;

  if (networkTime::needed()) {
    tell(notice, context, Notice::GETTING_TIME);
    out.waited = true;
    // needed() again: a step may have landed just before the wait began.
    if (networkTime::waitForNewStep() == networkTime::Wait::TIMED_OUT && networkTime::needed()) {
      tell(notice, context, Notice::TIMED_OUT);
      out.prepared = Prepared::TIMED_OUT;
      out.result.waiting = true;
      out.result.held = heldSessions::count();
      return out;
    }
  }
  if (out.waited) tell(notice, context, Notice::READY);
  out.prepared = Prepared::DATED;
  out.result = dateAndPublish();
  return out;
}

void requestBackground() { backgroundRequested = true; }

uint16_t pollBackground(const uint32_t nowMs) {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (!snapshot.hasStep) return 0;
  if (!backgroundRequested && snapshot.generation == handledGeneration) return 0;
  if (retryArmed && static_cast<int32_t>(nowMs - retryAt) < 0) return 0;

  // One budget for the whole backlog: its passes run on separate loop turns, and an outbox over 4 KB is dropped.
  const uint16_t budget = announcedInRun < MAX_ANNOUNCED_PER_CALL ? MAX_ANNOUNCED_PER_CALL - announcedInRun : 0;
  const Result result = dateAndPublish(BACKGROUND_PASSES, budget);
  announcedInRun = static_cast<uint16_t>(announcedInRun + result.announced);
  if (result.ok && (result.waiting ? result.needsStep : !result.more)) {
    announcedInRun = 0;
    backgroundRequested = false;
    handledGeneration = snapshot.generation;
    retryArmed = false;
    return result.announced;
  }
  if (result.ok && !result.waiting) return result.announced;  // the pass limit: the next loop carries on
  retryArmed = true;
  retryAt = nowMs + BACKGROUND_RETRY_MS;
  return result.announced;
}

namespace detail {
void resetBackground() {
  backgroundRequested = false;
  handledGeneration = UINT32_MAX;
  retryArmed = false;
  retryAt = 0;
  announcedInRun = 0;
}
}  // namespace detail

}  // namespace dating

#endif
