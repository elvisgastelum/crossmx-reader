#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>
#include <optional>

#include "SyncProcess.h"
#include "util/PluginEvents.h"

class GfxRenderer;

// The sync on the way into deep sleep: the shared process with the sleep trigger, so clock, statistics up, book and
// statistics down within 30 s. It draws nothing and asks nothing. What was not sent stays queued on the SD card, and
// the next run of any trigger carries on.
//
// The book step is Sync On Sleep of src/sync/SyncOnSleep.cpp, not wakeSync::bookStep: it never moves the page here, and
// a further position of the server is kept for the next open of the book (wakeSync::keepForOpen). Without a noted book
// it is skipped.
namespace sleepSync {

struct Result {
  std::optional<syncProcess::Report> report;  // for host tests; empty when no run was started
  uint16_t dated = 0;                         // held sessions moved into the log, so a stats sleep page is out of date
};

// Starts no run, and so no Wi-Fi, when Automatic Sync is off. The same without a connection when `joinFailed` says that
// a join of this sleep already failed or was refused, or when the battery is below wifiJoin's floor for sleep.
//
// `drain` bounds the delivery of the plugin events of the sessions just dated. It comes after the last step, with at
// most the time left of the run; without time left they stay queued.
//
// Main task only, after the reader has closed, outside any RenderLock or FrameBufferLoan, with the SD card mounted.
// Draw nothing from the framebuffer afterwards without filling it first: a loan returns it white.
Result run(GfxRenderer& renderer, bool joinFailed, const pluginevents::DrainLimits& drain);

}  // namespace sleepSync

#endif
