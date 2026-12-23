#if CROSSMX_READING_STATS

#include "SyncAge.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <type_traits>

#include "SleepPolicy.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {

// The bytes of the file.
struct Record {
  uint8_t version;
  uint8_t zero[3];
  uint32_t span;  // the power-on span that `at` belongs to; 0 for the clock chip, which runs through a power cut
  int64_t at;
};
static_assert(sizeof(Record) == 16 && std::is_trivially_copyable_v<Record>);

// The clock that runs through sleep. False when this board has none.
bool readClock(Record& out) {
  out = Record{syncAge::VERSION, {}, 0, 0};
  if (timeState::chipEpoch(out.at)) return true;
  if (!clockPolicy::keepsClock()) return false;
  out.span = timeSource::snapshot().span;
  out.at = timeState::rawTime();
  return true;
}

}  // namespace

void syncAge::restart() {
  Record record;
  if (!readClock(record)) return;
  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_WRONLY | O_CREAT | O_TRUNC);
  const bool wrote = file && file.write(&record, sizeof(record)) == sizeof(record);
  if (!file || !file.close() || !wrote) LOG_ERR("SYNC", "Time of the last sync not saved");
}

uint32_t syncAge::seconds() {
  Record now;
  if (!readClock(now) || !Storage.exists(PATH)) return sleepPolicy::NEVER;
  Record last;
  HalFile file = Storage.open(PATH, O_RDONLY);
  if (!file || file.read(&last, sizeof(last)) != static_cast<int>(sizeof(last))) return sleepPolicy::NEVER;
  if (last.version != VERSION || last.span != now.span || last.at > now.at) return sleepPolicy::NEVER;
  return static_cast<uint32_t>(std::min<int64_t>(now.at - last.at, sleepPolicy::NEVER - 1));
}

#endif
