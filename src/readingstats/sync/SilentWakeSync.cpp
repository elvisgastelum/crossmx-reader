#if CROSSMX_READING_STATS

#include "SilentWakeSync.h"

#include <BuildScratch.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdint>
#include <memory>

#include "AutomaticSync.h"
#include "ClockStep.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "StatsSteps.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/session/SessionEvent.h"
#include "readingstats/time/DeviceTime.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncRequest.h"
#include "sync/WakeSync.h"
#include "util/PluginEvents.h"
#include "util/Timezones.h"

namespace {

using syncProcess::StepId;

// What SyncRequest claims on a C3. The lender is normally GfxRenderer with its framebuffer; the display allocates that
// only when it starts, so this wake uses less heap than any sync with a screen. Unlike the framebuffer, this block is
// freed: every claim must have ended before run() returns. SyncRequest objects live only inside a step.
class RequestBuffer {
 public:
  RequestBuffer() : block(makeUniqueNoThrow<uint8_t[]>(SyncRequest::BUFFER_SIZE)) {
    if (block) buildscratch::lend(block.get(), SyncRequest::BUFFER_SIZE);
  }
  ~RequestBuffer() {
    if (block) buildscratch::reclaim();
  }
  RequestBuffer(const RequestBuffer&) = delete;
  RequestBuffer& operator=(const RequestBuffer&) = delete;

  explicit operator bool() const { return block != nullptr; }

 private:
  std::unique_ptr<uint8_t[]> block;
};

// The part of setup() in main.cpp that the steps rely on. Wiring that a step starts to need belongs in both.
void prepare() {
  SETTINGS.loadFromFile();
  timezones::applyToClock();  // the days of the statistics are local days
  APP_STATE.loadFromFile();
  readingSessionLog::setRawDeviceTime(deviceTime::forSystemClockBatch);
  dating::setPublished(sessionEvent::emitDated);
  // A session is announced once, when it is dated, so its subscribers must be known by then.
  if (heldSessions::count() > 0) pluginevents::refreshSubscriptions();
}

}  // namespace

std::optional<syncProcess::Report> silentWakeSync::run(GfxRenderer& renderer, const wifiJoin::StopFn stop,
                                                       void* const stopContext) {
  constexpr auto TRIGGER = syncProcess::Trigger::SILENT_WAKE;
  if (!automaticSync::allowsWifi(TRIGGER)) {
    LOG_INF("CLK", "Silent sync skipped: Automatic Sync is off");
    return std::nullopt;
  }
  prepare();

  auto context = syncProcess::contextFor(TRIGGER, /*startedAt=*/0);  // the limit counts from the wake
  if (!APP_STATE.openEpubPath.empty()) context.has = syncProcess::NEED_BOOK;
  context.stop = stop;
  context.stopContext = stopContext;

  auto stats = statsSteps::contextFor(TRIGGER, &renderer);
  wakeSync::FetchStep fetch{.bookPath = APP_STATE.openEpubPath};
  syncProcess::Steps steps;
  steps.clock = clockStep::make(context);
  steps.statsUp = statsSteps::up(stats);
  steps.book = wakeSync::fetchStep(fetch);
  steps.statsDown = statsSteps::down(stats);

  // Before the join, while the heap still has a block of that size.
  std::optional<RequestBuffer> requestBuffer;
  if ((steps.statsUp.needs | steps.statsDown.needs) & syncProcess::NEED_RENDERER) {
    requestBuffer.emplace();
    if (*requestBuffer) {
      steps.statsUp.needs &= ~syncProcess::NEED_RENDERER;
      steps.statsDown.needs &= ~syncProcess::NEED_RENDERER;
    } else {
      LOG_ERR("CLK", "No memory for the statistics of a silent sync");
    }
  }

  const syncProcess::Report report = syncProcess::run(context, steps);
  LOG_INF("CLK", "Silent sync: clock=%d up=%d book=%d down=%d kept=%d", static_cast<int>(report[StepId::CLOCK].status),
          static_cast<int>(report[StepId::STATS_UP].status), static_cast<int>(report[StepId::BOOK].status),
          static_cast<int>(report[StepId::STATS_DOWN].status), fetch.kept);
  return report;
}

#endif
