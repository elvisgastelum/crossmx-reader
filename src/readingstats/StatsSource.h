#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "StatsCache.h"
#include "StatsMath.h"
#include "sync/StatsParsers.h"

// The best account view this reader has offline: this device's local stats plus the cached
// snapshot of every other device (StatsPull DEVICE records). Reading Rhythm reads it. It never
// uses the network.
//
// Why a sum is safe: the local session log is always at least as new as this device's own
// upload, so this device's server copy is never read. StatsPull never caches it, and a record
// with this device's id is skipped anyway. Also skipped: the shared session id
// (KOReaderSyncClient::DEVICE_ID), whose figures can hold this reader's own sessions, a device the
// cached summary does not list, and a second record for a listed device.
//
// Two kinds of figures:
// - Sums (sessions, seconds, pages, time of day, weekday, seconds per day) are local plus each
//   other device once.
// - Day sets (calendar, reading days, streaks) join local days, other devices' days and the
//   account's overview history when it is cached. A day set never counts a day twice, so the
//   overview, which holds this device's days too, is safe to join. The overview's reading days and
//   longest streak are kept as floors: other devices send only DEVICE_DAYS of days.
//
// Scope is ALL_DEVICES when the summary is cached (it lists the devices) and its device list was
// not cut (devicesTotal, StatsPull::Info::devicesSkipped): a cut list would leave a device out
// under "All Devices". Otherwise the view is this device's local data and the scope says so.
// A listed device without a record adds nothing: the summary also lists readers that only upload
// sessions (docs/API.md), which have no snapshot. A device whose first fetch failed is missing
// the same way until the next Refresh.
namespace StatsSource {

enum class Scope : uint8_t { THIS_DEVICE, ALL_DEVICES };

// tr() text of the scope line each screen shows.
const char* scopeText(Scope scope);

// The other-device rule of build(), shared with StatsMerge.
// True when the cached summary's device list is whole (devicesTotal, devicesSkipped): only then can
// a view be ALL_DEVICES.
bool wholeDeviceList(const statsParsers::Summary& summary, uint8_t devicesSkipped);
// The summary slot (0 .. MAX_DEVICES - 1) of an other-device record's id, or -1 when the record is
// never added: an empty id, ownId or the shared session id (either case), or an id the summary
// does not list. A caller adds each slot once.
int countedSlot(const statsParsers::Summary& summary, const char* id, const char* ownId);

// About 0.5 KB: allocate it.
struct View {
  Scope scope = Scope::THIS_DEVICE;
  uint8_t otherDevices = 0;  // other devices added to the sums
  uint32_t sessions = 0;     // undated local sessions included, as in StatsCache totals
  uint64_t seconds = 0;
  uint32_t pages = 0;
  // Without today: local reading days, floored by the overview's count; other devices' days
  // are not joined.
  uint32_t readingDays = 0;
  // Day figures need today: false without a clock or while it reads before 2000. Then days and
  // calendarSeconds stay zero.
  bool hasDays = false;
  StatsMath::ScreenDays days;
  // Seconds read per calendar cell, the same cells as days.calendar. A calendar day the overview
  // marks read can hold 0 here: the overview gives no seconds.
  uint32_t calendarSeconds[StatsMath::CALENDAR_DAYS] = {};
};

// Reads the index-th cached other-device record (StatsPull::readDeviceStats); false when it
// cannot be read. Captureless, so the pure build() needs no SD card.
using DeviceReader = bool (*)(size_t index, statsParsers::DeviceStats& out);

// What the server cache holds.
struct Server {
  const statsParsers::Summary* summary = nullptr;    // nullptr: not cached (scope THIS_DEVICE)
  const statsParsers::Overview* overview = nullptr;  // nullptr: not cached
  uint8_t devicesSkipped = 0;                        // StatsPull::Info::devicesSkipped
  size_t deviceCount = 0;                            // records readDevice can read
  DeviceReader readDevice = nullptr;
  statsParsers::DeviceStats* scratch = nullptr;  // receives each record in turn
  const char* ownId = "";                        // statsDeviceId::get(); compared in either case
};

// Pure: builds out from the local cache Summary and the server cache. today:
// StatsMath::today(), or NO_DAY.
void build(const StatsCache::Summary& local, int32_t today, const Server& server, View& out);

// build() from the SD cache: StatsPull's info, summary, overview and device records, with
// statsDeviceId as ownId. local: a loaded StatsCache::Summary. When memory is short or nothing
// is cached, out is this device's data (THIS_DEVICE). Heap: the summary, overview and one
// device record, about 1.3 KB, freed on return.
void load(const StatsCache::Summary& local, int32_t today, View& out);

}  // namespace StatsSource

#endif
