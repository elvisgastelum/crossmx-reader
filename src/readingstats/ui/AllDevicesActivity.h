#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "DateNote.h"
#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"
#include "components/UiAppHost.h"
#include "readingstats/DateFormat.h"
#include "readingstats/StatsMath.h"
#include "readingstats/StatsSource.h"
#include "readingstats/sync/StatsParsers.h"
#include "readingstats/sync/StatsPull.h"
#include "readingstats/sync/UploadState.h"

namespace readingstats {

// What Confirm (and the header icon on touch boards) does on the All Devices screen.
enum class AllDevicesAction : uint8_t { NONE, REFRESH, OPEN_SYNC_SETTINGS };

// Finished books across the account, from the cached /stats/activity. Unknown when
// activity is not cached or its list was cut; thisYear is also unknown without a year.
struct FinishedCounts {
  bool known = false;
  bool thisYearKnown = false;
  uint32_t total = 0;
  uint32_t thisYear = 0;
};

// Day number of a Unix time in the local time zone of that moment; NO_DAY for 0.
inline int32_t localDayOf(const uint32_t unixSeconds) {
  if (unixSeconds == 0) return StatsMath::NO_DAY;
  return StatsMath::localDay(unixSeconds, StatsMath::utcOffsetMinutesAt(unixSeconds));
}

// year: calendar year of today, 0 when unknown.
inline FinishedCounts countFinished(const statsParsers::Activity* activity, const int year) {
  FinishedCounts out;
  if (activity == nullptr || activity->booksTotal > activity->bookCount) return out;
  out.known = true;
  out.thisYearKnown = year > 0;
  for (uint16_t i = 0; i < activity->bookCount; ++i) {
    const statsParsers::ActivityBook& book = activity->books[i];
    if (!StatsMath::isFinished(book.percentageBp, book.finishedAt != 0)) continue;
    ++out.total;
    if (year > 0 && finished::yearOfDay(localDayOf(book.finishedAt)) == year) ++out.thisYear;
  }
  return out;
}

// Calendar year for "Finished This Year": the board clock's today, else the
// server's today from a cached overview. 0 when neither is known.
inline int currentYear(const int32_t today, const statsParsers::Overview* overview) {
  if (today != StatsMath::NO_DAY) return finished::yearOfDay(today);
  if (overview != nullptr && overview->anchorDay >= 0) return finished::yearOfDay(overview->anchorDay);
  return 0;
}

// The fix for a state that Sync cannot clear. settingsVisited: the user came back
// from CrossPoint Sync on this screen, so a sign-in or server problem may be fixed.
inline AllDevicesAction actionFor(const StatsPull::State shown, const StatsPull::State precheck,
                                  const bool settingsVisited) {
  if (precheck == StatsPull::State::NOT_SET_UP || precheck == StatsPull::State::UNSUPPORTED) {
    return AllDevicesAction::OPEN_SYNC_SETTINGS;
  }
  if (precheck == StatsPull::State::NO_SESSIONS) return AllDevicesAction::NONE;
  if (!settingsVisited && (shown == StatsPull::State::SIGN_IN_FAILED || shown == StatsPull::State::UNSUPPORTED)) {
    return AllDevicesAction::OPEN_SYNC_SETTINGS;
  }
  return AllDevicesAction::REFRESH;
}

inline const char* actionLabel(const AllDevicesAction action) {
  switch (action) {
    case AllDevicesAction::REFRESH:
      return tr(STR_RS_ACTION_SYNC);
    case AllDevicesAction::OPEN_SYNC_SETTINGS:
      return tr(STR_RS_ACTION_OPEN_SYNC_SETTINGS);
    case AllDevicesAction::NONE:
      break;
  }
  return "";
}

// The message for a state, shown alone without data or as a note above the data.
inline const char* stateText(const StatsPull::State state) {
  switch (state) {
    case StatsPull::State::NOT_SET_UP:
      return tr(STR_RS_SYNC_NOT_SET_UP);
    case StatsPull::State::NEVER_SYNCED:
      return tr(STR_RS_NEVER_SYNCED);
    case StatsPull::State::SIGN_IN_FAILED:
      return tr(STR_RS_SYNC_SIGN_IN_FAILED);
    case StatsPull::State::UNSUPPORTED:
      return tr(STR_RS_SYNC_UNSUPPORTED);
    case StatsPull::State::FAILED:
      return tr(STR_RS_SYNC_FAILED);
    case StatsPull::State::NO_SESSIONS:
      return tr(STR_RS_NO_SESSIONS);
    case StatsPull::State::OK:
      break;
  }
  return nullptr;
}

// "Uploaded <date>, <time>", "Upload failed" or "Not uploaded yet" for this device's
// last stats upload. twelveHour: the clock format setting, as HalClock::formatTime.
inline void formatUploadStatus(char* out, const size_t size, const UploadState::LastUpload& last,
                               const bool twelveHour) {
  switch (last.result) {
    case UploadState::Result::NONE:
      snprintf(out, size, "%s", tr(STR_RS_NOT_UPLOADED));
      return;
    case UploadState::Result::FAILED:
      snprintf(out, size, "%s", tr(STR_RS_UPLOAD_FAILED));
      return;
    case UploadState::Result::UPLOADED:
      break;
  }
  char when[PagedStatsView::kLabelBytes] = "--";
  char date[PagedStatsView::kLabelBytes];
  if (last.at != 0 && finished::formatDay(date, sizeof(date), localDayOf(last.at))) {
    const int64_t local = int64_t{last.at} + int64_t{StatsMath::utcOffsetMinutesAt(last.at)} * 60;
    const unsigned minuteOfDay = static_cast<unsigned>(((local % 86400) + 86400) % 86400 / 60);
    const unsigned hour = minuteOfDay / 60;
    const unsigned minute = minuteOfDay % 60;
    if (twelveHour) {
      snprintf(when, sizeof(when), "%s, %u:%02u %s", date, hour % 12 == 0 ? 12u : hour % 12, minute,
               hour >= 12 ? "PM" : "AM");
    } else {
      snprintf(when, sizeof(when), "%s, %02u:%02u", date, hour, minute);
    }
  }
  snprintf(out, size, tr(STR_RS_UPLOADED_AT), when);
}

// What the screen shows, read from the server stats cache. Sections are nullptr when
// not cached.
struct AllDevicesData {
  StatsPull::State state = StatsPull::State::NEVER_SYNCED;
  uint32_t syncedAt = 0;  // last sync that returned OK; 0 when none or no clock
  const statsParsers::Summary* summary = nullptr;
  const statsParsers::Overview* overview = nullptr;
  FinishedCounts finished;
  int32_t today = StatsMath::NO_DAY;  // localStats::today().day
  // localStats::today().state. Trusted by default: no note.
  timeState::State dateState = timeState::State::Trusted;
  bool hasThisDevice = false;      // the local summary loaded
  uint32_t thisDeviceSeconds = 0;  // local total reading time
  // This device's local stats plus every other device's snapshot; nullptr when not built.
  const StatsSource::View* source = nullptr;
  UploadState::LastUpload lastUpload;  // this device's last stats upload
  bool twelveHour = false;             // clock format setting
};

// Text the view points at but does not copy. The screen owns it.
struct AllDevicesContent {
  char synced[96] = {};
  char uploaded[96] = {};
};

// Fills a PagedStatsView (or a test double with the same add calls) with the
// account-wide figures. Day figures and totals come from StatsSource (this device's
// local log plus each other device's snapshot) when it covers all devices, else from
// the server's account figures. Server day figures (Today, This Week, streaks) show
// on every board. When the date is known, a cached overview from another day shows
// "--" for Today, This Week and Current Streak: Sync brings them up to date. Never
// synced, those three show "--" too. Without an overview, the streaks come from the
// summary. A note says when the date is estimated or not known yet.
template <typename View>
void fillAllDevices(View& view, const AllDevicesData& data, AllDevicesContent& content) {
  const statsParsers::Summary* summary = data.summary;
  const statsParsers::Overview* overview = data.overview;
  if (summary == nullptr && overview == nullptr) {
    // FAILED says "Showing saved data", which is wrong with nothing saved.
    const char* text = data.state == StatsPull::State::FAILED ? nullptr : stateText(data.state);
    view.setStateMessage(text != nullptr ? text : tr(STR_RS_NEVER_SYNCED));
    return;
  }

  if (const char* note = stateText(data.state)) view.addNote(note);
  if (const char* note = dateNote(data.dateState)) view.addNote(note);
  // The overview's day figures are as old as the date is unknown: dashes while never synced.
  const bool noDate = !datesKnown(data.dateState);
  const StatsSource::View* src =
      data.source != nullptr && data.source->scope == StatsSource::Scope::ALL_DEVICES ? data.source : nullptr;

  char value[PagedStatsView::kValueBytes];
  const auto duration = [&value](const uint32_t seconds) -> const char* {
    DateFormat::formatDuration(value, sizeof(value), seconds);
    return value;
  };
  const auto number = [&value](const uint32_t n) -> const char* {
    snprintf(value, sizeof(value), "%" PRIu32, n);
    return value;
  };
  const auto days = [&value](const uint32_t n) -> const char* {
    snprintf(value, sizeof(value), tr(STR_RS_DAYS), static_cast<unsigned>(n));
    return value;
  };

  if (summary != nullptr) {
    char date[PagedStatsView::kLabelBytes];
    if (!finished::formatDay(date, sizeof(date), localDayOf(data.syncedAt))) snprintf(date, sizeof(date), "--");
    if (summary->devicesTotal == 1) {
      snprintf(content.synced, sizeof(content.synced), tr(STR_RS_SYNCED_AT_ONE), date);
    } else {
      snprintf(content.synced, sizeof(content.synced), tr(STR_RS_SYNCED_AT), date,
               static_cast<unsigned>(summary->devicesTotal));
    }
    view.addNote(content.synced);
  }
  formatUploadStatus(content.uploaded, sizeof(content.uploaded), data.lastUpload, data.twelveHour);
  view.addNote(content.uploaded);

  if (src != nullptr && src->hasDays) {
    // Local data is current, so there is no stale "--".
    view.addRow(tr(STR_RS_TODAY), duration(src->days.todaySeconds));
    view.addRow(tr(STR_RS_THIS_WEEK), duration(src->days.thisWeekSeconds));
    view.addRow(tr(STR_RS_CURRENT_STREAK), days(src->days.currentStreak));
    view.addRow(tr(STR_RS_LONGEST_STREAK), days(src->days.longestStreak));
  } else if (overview != nullptr) {
    const bool stale = noDate || (data.today != StatsMath::NO_DAY && overview->anchorDay != data.today);
    view.addRow(tr(STR_RS_TODAY), stale ? "--" : duration(overview->todaySeconds));
    view.addRow(tr(STR_RS_THIS_WEEK), stale ? "--" : duration(overview->weekSeconds));
    view.addRow(tr(STR_RS_CURRENT_STREAK), stale ? "--" : days(overview->currentStreak));
    view.addRow(tr(STR_RS_LONGEST_STREAK), days(overview->longestStreak));
  } else if (summary != nullptr) {
    // The overview GET failed: the summary still has both streaks (streak is the longest).
    const bool stale = noDate || (data.today != StatsMath::NO_DAY && summary->anchorDay != data.today);
    view.addRow(tr(STR_RS_CURRENT_STREAK), stale ? "--" : days(summary->currentStreak));
    view.addRow(tr(STR_RS_LONGEST_STREAK), days(summary->streak));
  }

  view.addHeading(tr(STR_RS_TOTALS));
  // Page counts exist only for sessions read since the page sidecar shipped.
  if (src != nullptr) {
    const uint32_t seconds = src->seconds > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(src->seconds);
    view.addRow(tr(STR_RS_TOTAL_TIME), duration(seconds));
    view.addRow(tr(STR_RS_SESSIONS), number(src->sessions));
    view.addRow(tr(STR_RS_READING_DAYS), number(src->readingDays));
    view.addRow(tr(STR_RS_PAGES_TURNED), src->pages > 0 ? number(src->pages) : "--");
  } else {
    view.addRow(tr(STR_RS_TOTAL_TIME), summary != nullptr ? duration(summary->seconds) : "--");
    view.addRow(tr(STR_RS_SESSIONS), summary != nullptr ? number(summary->sessions) : "--");
    view.addRow(tr(STR_RS_READING_DAYS), overview != nullptr ? number(overview->readingDays) : "--");
    view.addRow(tr(STR_RS_PAGES_TURNED), summary != nullptr && summary->pages > 0 ? number(summary->pages) : "--");
  }
  view.addRow(tr(STR_RS_BOOKS_FINISHED), data.finished.known ? number(data.finished.total) : "--");
  view.addRow(tr(STR_RS_FINISHED_THIS_YEAR), data.finished.thisYearKnown ? number(data.finished.thisYear) : "--");

  // Page items: 4 notes, 4 day rows, 7 totals, 3 devices = 18 of PagedStatsView::kMaxItems.
  view.addHeading(tr(STR_RS_DEVICES));
  view.addRow(tr(STR_RS_SCOPE_THIS_DEVICE), data.hasThisDevice ? duration(data.thisDeviceSeconds) : "--");
  // The source sums local plus every other device, so the others are the difference.
  if (src != nullptr && src->otherDevices > 0) {
    const uint64_t others = src->seconds > data.thisDeviceSeconds ? src->seconds - data.thisDeviceSeconds : 0;
    view.addRow(tr(STR_RS_OTHER_DEVICES), duration(others > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(others)));
  } else {
    view.addRow(tr(STR_RS_OTHER_DEVICES), "--");
  }
}

}  // namespace readingstats

// Reading stats merged across the devices on the sync account: this device's local
// log plus the cached snapshots of the others (StatsSource), with the server stats
// cache for finished books. Confirm (button boards) and the header sync icon (touch
// boards) run Sync, which uploads this device's stats and downloads all devices'
// (StatsNetSession::refresh), or open CrossPoint Sync.
class AllDevicesActivity final : public Activity, private UiAppHost {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  AllDevicesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsAllDevices", renderer, mappedInput), UiAppHost(renderer) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  static void allDevicesScreen(UiScreen& screen, void* user);
  static void onSyncEvent(const freeink::ui::ActionEvent& event, void* user);

  // Reads the cache and rebuilds the view; shown is the state to report.
  void load(StatsPull::State shown);
  void refresh();
  void openSyncSettings();

  readingstats::PagedStatsView view;
  readingstats::AllDevicesContent content;
  readingstats::AllDevicesAction action = readingstats::AllDevicesAction::NONE;
  bool settingsVisited = false;
  bool syncRequested_ = false;  // set by the sync tap, run by loop() outside the touch routing
  bool opened_ = false;         // first frame drawn: it clears the previous screen with HALF_REFRESH
};
#endif
