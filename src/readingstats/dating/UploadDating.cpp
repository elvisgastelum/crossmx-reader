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
    if (networkTime::waitForStep() == networkTime::Wait::TIMED_OUT) {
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

void pollBackground(const uint32_t nowMs) {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (!snapshot.hasStep) return;
  if (!backgroundRequested && snapshot.generation == handledGeneration) return;
  if (retryArmed && static_cast<int32_t>(nowMs - retryAt) < 0) return;

  const Result result = dateAndPublish();
  if (result.ok && !result.waiting && !result.more) {
    backgroundRequested = false;
    handledGeneration = snapshot.generation;
    retryArmed = false;
    return;
  }
  if (result.ok && !result.waiting) return;  // the pass limit: the next loop carries on, no backoff
  retryArmed = true;
  retryAt = nowMs + BACKGROUND_RETRY_MS;
}

namespace detail {
void resetBackground() {
  backgroundRequested = false;
  handledGeneration = UINT32_MAX;
  retryArmed = false;
  retryAt = 0;
}
}  // namespace detail

}  // namespace dating

#endif
