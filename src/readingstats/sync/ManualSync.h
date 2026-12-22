#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "StatsPull.h"
#include "SyncProcess.h"

class GfxRenderer;

// The sync the user starts: the shared process with the manual trigger, so clock, statistics up, book and statistics
// down, without an overall limit. `stop` cancels it: the request under way is aborted and no other is sent. What the
// server acknowledged before stays acknowledged; the rest stays queued on the SD card for the next run of any trigger.
//
// The Automatic Sync setting is not asked.
namespace manualSync {

enum class Outcome : uint8_t {
  DONE,
  UNFINISHED,
  FAILED,
  NO_WIFI,
  CANCELLED,
  NO_ACCOUNT,  // nothing ran and Wi-Fi was not used: open the sync settings
};

struct Options {
  GfxRenderer& renderer;
  // The requests of the open book; null without one, and the step is skipped (Skip::NO_BOOK). On a C3 it lends the
  // framebuffer itself. It must free what it loaded: the next step needs the heap for TLS.
  syncProcess::StepFn book = nullptr;
  // As in syncProcess::Context: it may draw.
  void (*onStep)(void* context, syncProcess::StepId step, const syncProcess::Report& report) = nullptr;
  void* context = nullptr;          // for book and onStep
  wifiJoin::StopFn stop = nullptr;  // once true it must stay true
  void* stopContext = nullptr;
};

struct Result {
  Outcome outcome = Outcome::NO_ACCOUNT;
  syncProcess::Report report;
  // What the download ended with; NEVER_SYNCED when it did not run.
  StatsPull::State downloaded = StatsPull::State::NEVER_SYNCED;
};

// Joins a saved network when Wi-Fi is down, and then turns the radio off at the end. A connection that was already up
// stays up. Plugin events of sessions dated in this run go out after the last step.
//
// Main task only, outside any RenderLock or FrameBufferLoan, with the SD card mounted. Draw the whole screen
// afterwards: a loan returns the framebuffer white.
Result run(const Options& options);

}  // namespace manualSync

#endif
