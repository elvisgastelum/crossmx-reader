#if CROSSMX_READING_STATS
#include "StatsSource.h"

#include <I18n.h>
#include <KOReaderSyncClient.h>
#include <Memory.h>
#include <strings.h>

#include <algorithm>
#include <string>

#include "sync/StatsDeviceId.h"
#include "sync/StatsPull.h"

namespace StatsSource {
namespace {

using StatsMath::NO_DAY;

// Days joined for streaks and reading days, ending today: the overview's whole history.
constexpr int32_t kJoinDays = statsParsers::MAX_OVERVIEW_DAYS;
constexpr size_t kJoinBytes = (kJoinDays + 7) / 8;

// Bit N is today - N.
struct DaySet {
  uint8_t bits[kJoinBytes] = {};

  bool has(const int32_t today, const int32_t day) const {
    const int32_t back = today - day;
    if (back < 0 || back >= kJoinDays) return false;
    return (bits[back / 8] >> (back % 8)) & 1;
  }
  void add(const int32_t today, const int32_t day) {
    const int32_t back = today - day;
    if (back < 0 || back >= kJoinDays) return;
    bits[back / 8] |= static_cast<uint8_t>(1u << (back % 8));
  }
};

uint32_t addCapped(const uint32_t a, const uint32_t b) { return b > UINT32_MAX - a ? UINT32_MAX : a + b; }

// Days of the overview's history the server set; bit N is anchorDay - N.
uint32_t historyDays(const statsParsers::Overview& overview) {
  if (overview.anchorDay == NO_DAY) return 0;
  return std::min<uint32_t>(overview.days, uint32_t{overview.historyBytes} * 8);
}

bool serverRead(const statsParsers::Overview& overview, const uint32_t back) {
  return back < historyDays(overview) && ((overview.history[back / 8] >> (back % 8)) & 1);
}

bool sameId(const char* a, const char* b) { return strcasecmp(a, b) == 0; }

// This device and the shared session id: never added (see StatsSource.h).
bool excludedId(const char* id, const char* ownId) {
  return id[0] == '\0' || sameId(id, ownId) || sameId(id, KOReaderSyncClient::DEVICE_ID);
}

// Index of id in the summary's device list; -1 when it is not listed.
int listedSlot(const statsParsers::Summary& summary, const char* id) {
  const size_t count = std::min<size_t>(summary.deviceCount, statsParsers::MAX_DEVICES);
  for (size_t i = 0; i < count; i++) {
    if (sameId(summary.devices[i].id, id)) return static_cast<int>(i);
  }
  return -1;
}

// First day of the calendar: Monday 11 weeks before this week's Monday.
int32_t firstCalendarDay(const int32_t today) {
  return today - StatsMath::weekday(today) - static_cast<int32_t>(StatsMath::CALENDAR_DAYS - 7);
}

void addCalendarSeconds(View& out, const int32_t today, const int32_t day, const uint32_t seconds) {
  const int32_t cell = day - firstCalendarDay(today);
  if (day > today || cell < 0 || cell >= static_cast<int32_t>(StatsMath::CALENDAR_DAYS)) return;
  out.calendarSeconds[cell] = addCapped(out.calendarSeconds[cell], seconds);
}

void addDevice(View& out, const int32_t today, const statsParsers::DeviceStats& device, DaySet& joined) {
  out.otherDevices++;
  out.sessions = addCapped(out.sessions, device.sessions);
  out.seconds += device.seconds;
  out.pages = addCapped(out.pages, device.pages);
  if (!out.hasDays) return;
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) {
    out.days.tod[i] = addCapped(out.days.tod[i], device.tod[i]);
  }
  for (size_t i = 0; i < 7; i++) out.days.dow[i] = addCapped(out.days.dow[i], device.dow[i]);
  if (device.lastDay == NO_DAY) return;
  for (size_t n = 0; n < statsParsers::DEVICE_DAYS; n++) {
    const int32_t day = device.lastDay - static_cast<int32_t>(n);
    if (day < 0) break;
    if (device.daySeconds[n] == 0) continue;
    joined.add(today, day);
    addCalendarSeconds(out, today, day, device.daySeconds[n]);
  }
}

// Recent days, calendar, streaks and reading days from the joined day set and calendarSeconds.
void finishDays(View& out, const int32_t today, const DaySet& joined, const DaySet& own,
                const statsParsers::Overview* overview) {
  StatsMath::ScreenDays& days = out.days;
  const int32_t first = firstCalendarDay(today);
  for (size_t i = 0; i < StatsMath::CALENDAR_DAYS; i++) {
    days.calendar[i] = joined.has(today, first + static_cast<int32_t>(i)) ? 1 : 0;
  }

  const int32_t firstRecent = today - static_cast<int32_t>(StatsMath::RECENT_DAYS - 1);
  uint64_t sum = 0;
  days.thisWeekSeconds = 0;
  const int32_t monday = today - StatsMath::weekday(today);
  for (size_t i = 0; i < StatsMath::RECENT_DAYS; i++) {
    const int32_t day = firstRecent + static_cast<int32_t>(i);
    days.lastDaysSeconds[i] = out.calendarSeconds[day - first];
    sum += days.lastDaysSeconds[i];
    if (day >= monday) days.thisWeekSeconds = addCapped(days.thisWeekSeconds, days.lastDaysSeconds[i]);
  }
  days.todaySeconds = days.lastDaysSeconds[StatsMath::RECENT_DAYS - 1];
  days.sevenDayAvgSeconds = static_cast<uint32_t>(sum / StatsMath::RECENT_DAYS);

  uint32_t current = 0;
  for (int32_t d = joined.has(today, today) ? today : today - 1; joined.has(today, d); d--) current++;
  uint32_t longest = 0;
  uint32_t run = 0;
  uint32_t extraDays = 0;  // joined days the local cache does not hold
  for (int32_t back = kJoinDays - 1; back >= 0; back--) {
    const int32_t day = today - back;
    if (!joined.has(today, day)) {
      run = 0;
      continue;
    }
    longest = std::max(longest, ++run);
    if (!own.has(today, day)) extraDays++;
  }

  current = std::max(days.currentStreak, current);
  // The server's run may start before its history window; it holds only on the same day.
  if (overview != nullptr && overview->anchorDay == today) current = std::max(current, overview->currentStreak);
  days.currentStreak = current;
  days.longestStreak = std::max({days.longestStreak, longest, current});
  if (overview != nullptr) days.longestStreak = std::max(days.longestStreak, overview->longestStreak);
  out.readingDays = addCapped(out.readingDays, extraDays);
}

}  // namespace

const char* scopeText(const Scope scope) {
  return scope == Scope::ALL_DEVICES ? tr(STR_RS_SCOPE_ALL_DEVICES) : tr(STR_RS_SCOPE_THIS_DEVICE);
}

bool wholeDeviceList(const statsParsers::Summary& summary, const uint8_t devicesSkipped) {
  return devicesSkipped == 0 && summary.devicesTotal <= summary.deviceCount;
}

int countedSlot(const statsParsers::Summary& summary, const char* id, const char* ownId) {
  if (id == nullptr || excludedId(id, ownId)) return -1;
  return listedSlot(summary, id);
}

void build(const StatsCache::Summary& local, const int32_t today, const Server& server, View& out) {
  out = View{};
  out.sessions = local.sessions;
  out.seconds = local.seconds;
  out.pages = local.pages;
  out.readingDays = local.readingDays;
  out.hasDays = local.screenDays(today != NO_DAY, today, out.days);

  DaySet own;
  if (out.hasDays) {
    for (uint16_t i = 0; i < local.dayCount && i < StatsCache::MAX_DAYS; i++) {
      own.add(today, local.days[i]);
      addCalendarSeconds(out, today, local.days[i], local.daySeconds[i]);
    }
  }

  const statsParsers::Summary* summary = server.summary;
  if (summary == nullptr || !wholeDeviceList(*summary, server.devicesSkipped)) return;
  out.scope = Scope::ALL_DEVICES;

  DaySet joined = own;
  const statsParsers::Overview* overview = server.overview;
  if (out.hasDays && overview != nullptr) {
    for (uint32_t back = 0; back < historyDays(*overview); back++) {
      if (serverRead(*overview, back)) joined.add(today, overview->anchorDay - static_cast<int32_t>(back));
    }
  }

  uint32_t claimed = 0;  // bit N: summary->devices[N] was added
  for (size_t i = 0; i < server.deviceCount && server.readDevice != nullptr && server.scratch != nullptr; i++) {
    statsParsers::DeviceStats& device = *server.scratch;
    if (!server.readDevice(i, device)) continue;
    const int slot = countedSlot(*summary, device.device.id, server.ownId);
    if (slot < 0 || (claimed >> slot) & 1u) continue;
    claimed |= 1u << slot;
    addDevice(out, today, device, joined);
  }

  if (out.hasDays) finishDays(out, today, joined, own, overview);
  if (overview != nullptr) out.readingDays = std::max(out.readingDays, overview->readingDays);
}

void load(const StatsCache::Summary& local, const int32_t today, View& out) {
  // The cached sections, about 1.3 KB: too big for the task stack.
  struct Cached {
    statsParsers::Summary summary;
    statsParsers::Overview overview;
    statsParsers::DeviceStats device;
  };
  Server server;
  StatsPull::Info info;
  auto cached = makeUniqueNoThrow<Cached>();
  std::string ownId;  // 12 characters: no heap with the small-string buffer
  if (cached && StatsPull::loadInfo(info) && StatsPull::loadSummary(cached->summary)) {
    ownId = statsDeviceId::get();
    server.summary = &cached->summary;
    if (StatsPull::loadOverview(cached->overview)) server.overview = &cached->overview;
    server.devicesSkipped = info.devicesSkipped;
    server.deviceCount = info.deviceCount;
    server.readDevice = [](const size_t index, statsParsers::DeviceStats& record) {
      return StatsPull::readDeviceStats(index, record);
    };
    server.scratch = &cached->device;
    server.ownId = ownId.c_str();
  }
  build(local, today, server, out);
}

}  // namespace StatsSource

#endif
