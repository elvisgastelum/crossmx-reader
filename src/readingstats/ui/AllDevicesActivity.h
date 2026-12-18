#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"
#include "readingstats/DateFormat.h"
#include "readingstats/StatsMath.h"
#include "readingstats/sync/StatsParsers.h"
#include "readingstats/sync/StatsPull.h"

namespace readingstats {

// Devices listed, this device first. Each takes a row and a date note; with the
// other items that keeps the page content within PagedStatsView::kMaxItems.
constexpr uint8_t kAllDevicesMaxDevices = 5;

// What the Confirm button does on the All Devices screen.
enum class AllDevicesAction : uint8_t { NONE, REFRESH, OPEN_SYNC_SETTINGS };

// Books at 100% across the account, from the cached /stats/activity. Unknown when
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
    if (book.percentageBp < StatsMath::FINISHED_BP) continue;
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

// The fix for a state that Refresh cannot clear. settingsVisited: the user came back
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
      return tr(STR_RS_ACTION_REFRESH);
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

// What the screen shows, read from the server stats cache. Sections are nullptr when
// not cached.
struct AllDevicesData {
  StatsPull::State state = StatsPull::State::NEVER_SYNCED;
  uint32_t syncedAt = 0;  // last refresh that returned OK; 0 when none or no clock
  const statsParsers::Summary* summary = nullptr;
  const statsParsers::Overview* overview = nullptr;
  FinishedCounts finished;
  int32_t today = StatsMath::NO_DAY;  // StatsMath::today()
  const char* thisDeviceId = "";      // statsDeviceId::get()
};

// Text the view points at but does not copy. The screen owns it.
struct AllDevicesContent {
  char synced[96] = {};
  char deviceDates[kAllDevicesMaxDevices][PagedStatsView::kLabelBytes] = {};
};

// Fills a PagedStatsView (or a test double with the same add calls) with the
// account-wide figures. Server day figures (Today, This Week, streaks) show on
// every board, so the X4 without a clock gets them too. With a set clock, a
// cached overview from another day shows "--" for Today, This Week and Current
// Streak: Refresh brings them up to date. Without an overview, the streaks come
// from the summary.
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
    snprintf(content.synced, sizeof(content.synced), tr(STR_RS_SYNCED_AT), date,
             static_cast<unsigned>(summary->devicesTotal));
    view.addNote(content.synced);
  }

  if (overview != nullptr) {
    const bool stale = data.today != StatsMath::NO_DAY && overview->anchorDay != data.today;
    view.addRow(tr(STR_RS_TODAY), stale ? "--" : duration(overview->todaySeconds));
    view.addRow(tr(STR_RS_THIS_WEEK), stale ? "--" : duration(overview->weekSeconds));
    view.addRow(tr(STR_RS_CURRENT_STREAK), stale ? "--" : days(overview->currentStreak));
    view.addRow(tr(STR_RS_LONGEST_STREAK), days(overview->longestStreak));
  } else if (summary != nullptr) {
    // The overview GET failed: the summary still has both streaks (streak is the longest).
    const bool stale = data.today != StatsMath::NO_DAY && summary->anchorDay != data.today;
    view.addRow(tr(STR_RS_CURRENT_STREAK), stale ? "--" : days(summary->currentStreak));
    view.addRow(tr(STR_RS_LONGEST_STREAK), days(summary->streak));
  }

  view.addHeading(tr(STR_RS_TOTALS));
  view.addRow(tr(STR_RS_TOTAL_TIME), summary != nullptr ? duration(summary->seconds) : "--");
  view.addRow(tr(STR_RS_SESSIONS), summary != nullptr ? number(summary->sessions) : "--");
  view.addRow(tr(STR_RS_READING_DAYS), overview != nullptr ? number(overview->readingDays) : "--");
  // Page counts exist only for sessions read since the page sidecar shipped.
  view.addRow(tr(STR_RS_PAGES_TURNED), summary != nullptr && summary->pages > 0 ? number(summary->pages) : "--");
  view.addRow(tr(STR_RS_BOOKS_FINISHED), data.finished.known ? number(data.finished.total) : "--");
  view.addRow(tr(STR_RS_FINISHED_THIS_YEAR), data.finished.thisYearKnown ? number(data.finished.thisYear) : "--");

  if (summary == nullptr || summary->deviceCount == 0) return;
  view.addHeading(tr(STR_RS_DEVICES));
  // This device first, so the cap never hides it.
  uint8_t order[statsParsers::MAX_DEVICES];
  uint8_t count = 0;
  for (uint8_t i = 0; i < summary->deviceCount; ++i) {
    if (strcasecmp(summary->devices[i].id, data.thisDeviceId) == 0) {
      order[count++] = i;
      break;
    }
  }
  const bool tagged = count > 0;
  for (uint8_t i = 0; i < summary->deviceCount; ++i) {
    if (!tagged || order[0] != i) order[count++] = i;
  }
  if (count > kAllDevicesMaxDevices) count = kAllDevicesMaxDevices;
  for (uint8_t n = 0; n < count; ++n) {
    const statsParsers::Device& device = summary->devices[order[n]];
    const char* name = device.name[0] != '\0' ? device.name : device.id;
    char label[PagedStatsView::kLabelBytes];
    if (tagged && n == 0) {
      snprintf(label, sizeof(label), "%s %s", name, tr(STR_RS_THIS_DEVICE_TAG));
    } else {
      snprintf(label, sizeof(label), "%s", name);
    }
    char* date = content.deviceDates[n];
    const bool dated = finished::formatDay(date, sizeof(content.deviceDates[n]), localDayOf(device.updatedAt));
    if (!view.addRow(label, dated ? "" : "--")) return;
    if (dated && !view.addNote(date)) return;
  }
}

}  // namespace readingstats

// Reading stats merged across the devices on the sync account, from the server
// stats cache. Confirm runs a Refresh (StatsNetSession) or opens CrossPoint Sync.
class AllDevicesActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  AllDevicesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsAllDevices", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  // Reads the cache and rebuilds the view; shown is the state to report.
  void load(StatsPull::State shown);
  void refresh();
  void openSyncSettings();

  readingstats::PagedStatsView view;
  readingstats::AllDevicesContent content;
  readingstats::AllDevicesAction action = readingstats::AllDevicesAction::NONE;
  bool settingsVisited = false;
};
#endif
