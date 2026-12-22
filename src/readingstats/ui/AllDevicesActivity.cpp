#if CROSSMX_READING_STATS
#include "AllDevicesActivity.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/settings/KOReaderSettingsActivity.h"
#include "components/CatalogScreens.h"
#include "components/icons/listIcons.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/sync/BackCancel.h"
#include "readingstats/sync/StatsNetSession.h"
#include "sync/SyncRequest.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_SYNC = 1;
}  // namespace

std::unique_ptr<Activity> AllDevicesActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<AllDevicesActivity>(renderer, mappedInput);
}

void AllDevicesActivity::onEnter() {
  Activity::onEnter();
  resetUi();
  app.on(ACTION_SYNC, &AllDevicesActivity::onSyncEvent, this);
  app.setScreen(&AllDevicesActivity::allDevicesScreen, this);
  load(StatsPull::state());
  requestUpdate();
}

void AllDevicesActivity::allDevicesScreen(UiScreen& screen, void* user) {
  auto* self = static_cast<AllDevicesActivity*>(user);
  // The sync icon is a header button on touch boards; button boards use Confirm.
  const bool icon = self->mappedInput.hasTouch() && self->action == readingstats::AllDevicesAction::REFRESH;
  catalogScreenHeader(screen, self->renderer, tr(STR_RS_ALL_DEVICES),
                      icon ? fui::bitmapFromIcon(icon_refresh_cw_32) : fui::BitmapRef{},
                      icon ? ACTION_SYNC : fui::NO_ACTION);
}

void AllDevicesActivity::onSyncEvent(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<AllDevicesActivity*>(user);
  // Only note the tap: the sync blocks, so loop() runs it after the touch routing has finished.
  self->app.clearTapFlash();
  self->syncRequested_ = true;
}

void AllDevicesActivity::load(const StatsPull::State shown) {
  const localStats::Today now = localStats::today();
  const int32_t today = now.day;
  readingstats::AllDevicesData data;
  data.state = shown;
  data.today = today;
  data.dateState = now.state;
  StatsPull::Info info;
  const bool cached = StatsPull::loadInfo(info);
  if (cached) data.syncedAt = info.syncedAt;

  data.lastUpload = UploadState::lastUpload(SyncRequest::account());
  data.twelveHour = SETTINGS.clockFormat == 1;

  // The local Summary (about 4.5 KB) lives only while the source View (about 0.5 KB)
  // is built, before the server data below is allocated. Any failure here leaves
  // the source out and the screen shows the server figures.
  std::unique_ptr<StatsSource::View> source;
  if (StatsCache::update() != StatsCache::UpdateResult::FAILED) {
    auto local = makeUniqueNoThrow<StatsCache::Summary>();
    source = makeUniqueNoThrow<StatsSource::View>();
    if (local && source && localStats::load(*local)) {
      data.hasThisDevice = true;
      data.thisDeviceSeconds = local->seconds > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(local->seconds);
      StatsSource::load(*local, today, *source);
    } else {
      source.reset();
    }
  }
  data.source = source.get();

  // Summary (under 1 KB) and Overview (about 0.1 KB) live until the view is
  // filled, as does the source View; Activity (about 3 KB) only while its
  // finished books are counted. All are freed before the screen shows.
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
  BackCancel back(mappedInput);
  const StatsPull::State result = StatsNetSession::refresh(
      renderer,
      [](void* self, const dating::Notice notice) {
        auto* const activity = static_cast<AllDevicesActivity*>(self);
        {
          RenderLock lock;
          activity->view.setStateMessage(notice == dating::Notice::GETTING_TIME ? tr(STR_RS_CLOCK_GETTING_TIME)
                                         : notice == dating::Notice::TIMED_OUT  ? tr(STR_RS_CLOCK_TIME_TIMEOUT)
                                                                                : tr(STR_RS_SYNCING));
        }
        activity->requestUpdateAndWait();
      },
      this, BackCancel::stop, &back);
  back.waitForRelease();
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
  const auto route = routeTouch(mappedInput);
  if (route.routed && app.invalidated()) requestUpdate();
  if (syncRequested_) {
    syncRequested_ = false;
    if (action == readingstats::AllDevicesAction::REFRESH) refresh();
    return;
  }
  if (route) return;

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
  renderer.clearScreen();
  renderUi();
  view.drawContent(renderer, mappedInput, readingstats::actionLabel(action));
  renderer.displayBuffer(opened_ ? HalDisplay::FAST_REFRESH : HalDisplay::HALF_REFRESH);
  opened_ = true;
}
#endif
