#if CROSSMX_READING_STATS
#include "AllDevicesActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <string>

#include "MappedInputManager.h"
#include "activities/settings/KOReaderSettingsActivity.h"
#include "readingstats/sync/StatsDeviceId.h"
#include "readingstats/sync/StatsNetSession.h"
#include "sync/ReadingSessionLog.h"

std::unique_ptr<Activity> AllDevicesActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<AllDevicesActivity>(renderer, mappedInput);
}

void AllDevicesActivity::onEnter() {
  Activity::onEnter();
  load(StatsPull::state());
  requestUpdate();
}

void AllDevicesActivity::load(const StatsPull::State shown) {
  const int32_t today = StatsMath::today(halClock.isAvailable(), readingSessionLog::clockNow());
  readingstats::AllDevicesData data;
  data.state = shown;
  data.today = today;
  StatsPull::Info info;
  const bool cached = StatsPull::loadInfo(info);
  if (cached) data.syncedAt = info.syncedAt;

  // Summary (under 1 KB) and Overview (about 0.1 KB) live until the view is
  // filled; Activity (about 3 KB) only while its finished books are counted.
  // All are freed before the screen shows.
  std::unique_ptr<statsParsers::Summary> summary;
  std::unique_ptr<statsParsers::Overview> overview;
  bool oom = false;
  if (cached && info.hasSummary) {
    summary = makeUniqueNoThrow<statsParsers::Summary>();
    oom |= !summary;
    if (summary && !StatsPull::loadSummary(*summary)) summary.reset();
  }
  if (cached && info.hasOverview) {
    overview = makeUniqueNoThrow<statsParsers::Overview>();
    oom |= !overview;
    if (overview && !StatsPull::loadOverview(*overview)) overview.reset();
  }
  if (cached && info.hasActivity) {
    std::unique_ptr<statsParsers::Activity> activity = makeUniqueNoThrow<statsParsers::Activity>();
    oom |= !activity;
    if (activity && StatsPull::loadActivity(*activity)) {
      data.finished = readingstats::countFinished(activity.get(), readingstats::currentYear(today, overview.get()));
    }
  }
  data.summary = summary.get();
  data.overview = overview.get();
  const std::string deviceId = statsDeviceId::get();
  data.thisDeviceId = deviceId.c_str();
  const readingstats::AllDevicesAction next = readingstats::actionFor(shown, StatsPull::precheck(), settingsVisited);

  RenderLock lock;
  view.clear();
  action = next;
  if (oom) {
    LOG_ERR("RSALL", "OOM: server stats");
    view.setStateMessage(tr(STR_MEMORY_ERROR));
    return;
  }
  readingstats::fillAllDevices(view, data, content);
}

void AllDevicesActivity::refresh() {
  {
    RenderLock lock;
    view.clear();
    view.setStateMessage(tr(STR_RS_SYNCING));
    action = readingstats::AllDevicesAction::NONE;
  }
  // The progress line must reach the panel before the framebuffer is lent.
  requestUpdateAndWait();
  const StatsPull::State result = StatsNetSession::refresh(renderer);
  settingsVisited = false;
  load(result);
  requestUpdate();
}

void AllDevicesActivity::openSyncSettings() {
  auto settings = makeUniqueNoThrow<KOReaderSettingsActivity>(renderer, mappedInput);
  if (!settings) {
    LOG_ERR("RSALL", "OOM: KOReaderSettingsActivity");
    return;
  }
  startActivityForResult(std::move(settings), [this](const ActivityResult&) {
    settingsVisited = true;
    load(StatsPull::state());
  });
}

void AllDevicesActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    switch (action) {
      case readingstats::AllDevicesAction::REFRESH:
        refresh();
        return;
      case readingstats::AllDevicesAction::OPEN_SYNC_SETTINGS:
        openSyncSettings();
        return;
      case readingstats::AllDevicesAction::NONE:
        break;
    }
  }
  bool changed;
  {
    RenderLock lock;
    changed = view.handleInput(mappedInput);
  }
  if (changed) requestUpdate();
}

void AllDevicesActivity::render(RenderLock&&) {
  view.render(renderer, mappedInput, tr(STR_RS_ALL_DEVICES), readingstats::actionLabel(action));
}
#endif
