#include "ReaderSession.h"

#include <algorithm>

namespace {
constexpr uint32_t MIN_DWELL_SECONDS = 2;
constexpr uint32_t MAX_DWELL_SECONDS = 1800;
}  // namespace

uint16_t ReaderSession::clampProgress(const int progressBp) {
  return static_cast<uint16_t>(std::clamp(progressBp, 0, 10000));
}

void ReaderSession::noteTurn(const bool forward, const bool succeeded) {
  pendingForward = forward && succeeded;
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  if (pendingForward && forwardPageCount < UINT16_MAX) ++forwardPageCount;
#endif
}

#if CROSSMX_READING_STATS  // crossmx: reading-stats
void ReaderSession::noteTurns(const bool forward, const int succeededTurns) {
  noteTurn(forward, succeededTurns > 0);
  if (!pendingForward) return;
  // noteTurn counted the first turn; add the rest without passing UINT16_MAX.
  const int extra = std::min(succeededTurns - 1, static_cast<int>(UINT16_MAX - forwardPageCount));
  forwardPageCount = static_cast<uint16_t>(forwardPageCount + extra);
}
#endif

void ReaderSession::onRenderComplete(const uint32_t monotonicMs, const int64_t sessionEpoch, const bool epochFromChip,
                                     const int progressBp) {
  const uint16_t progress = clampProgress(progressBp);
  if (pendingForward && hasAnchor && anchorEpoch > 0) {
    const uint32_t elapsedSeconds = (monotonicMs - anchorMs) / 1000;
    if (elapsedSeconds >= MIN_DWELL_SECONDS) {
      const uint32_t contribution = std::min(elapsedSeconds, MAX_DWELL_SECONDS);
      if (duration == 0) {
        startEpoch = anchorEpoch;
        startChip = anchorChip;
#if CROSSMX_READING_STATS  // crossmx: reading-stats
        startTagValue = anchorTag;
#endif
        startProgress = anchorProgress;
        endProgress = anchorProgress;
      }
      duration += contribution;
      endProgress = std::max(endProgress, progress);
    }
  }

  anchorMs = monotonicMs;
  anchorEpoch = sessionEpoch;
  anchorChip = epochFromChip;
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  anchorTag = nextTag;
#endif
  anchorProgress = progress;
  hasAnchor = true;
  pendingForward = false;
}

void ReaderSession::reset() {
  anchorMs = 0;
  anchorEpoch = 0;
  startEpoch = 0;
  anchorChip = false;
  startChip = false;
  duration = 0;
  anchorProgress = 0;
  startProgress = 0;
  endProgress = 0;
  hasAnchor = false;
  pendingForward = false;
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  forwardPageCount = 0;
  nextTag = {};
  anchorTag = {};
  startTagValue = {};
#endif
}
