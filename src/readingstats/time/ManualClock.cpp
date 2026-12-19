#if CROSSMX_READING_STATS

#include "ManualClock.h"

#include <Arduino.h>
#include <Preferences.h>

#include "TimeSource.h"
#include "TimeState.h"

namespace manualClock {

namespace {
// The window timeState and lib/TrustedTime accept as a date: 2025-01-01 UTC to 2100-01-01 UTC.
constexpr int64_t MIN_PLAUSIBLE = 1735689600LL;
constexpr int64_t MAX_PLAUSIBLE = 4102444800LL;

constexpr char NVS_SPACE[] = "rsmanual";
constexpr char NVS_KEY[] = "rec";

// The NVS offset, written with one key so a power cut leaves the old record or the new one.
struct NvsRecord {
  uint8_t version;
  uint8_t pad[3];
  uint32_t span;
  uint32_t stepGeneration;
  uint32_t offsetGeneration;
  int64_t offset;     // manual UTC minus the chip reading at the set
  int64_t chipAtSet;  // the chip reading at the set; a chip reading earlier than this voids the record
};
static_assert(sizeof(NvsRecord) == 32, "NvsRecord is stored as is");
constexpr uint8_t NVS_VERSION = 1;

// The RAM copy of the NVS record, read once per boot. The render task reads it, the main task writes it: every
// access copies the struct in or out under `lock`; NVS I/O never runs inside it.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
NvsRecord nvsRecord;
bool nvsLoaded = false;
bool nvsPresent = false;
bool nvsVoidSeen = false;  // a read found the record void; poll() removes it from NVS
uint32_t polledGeneration = UINT32_MAX;

// Reads NVS once per boot; any task. A store() that ran meanwhile wins.
void load() {
  portENTER_CRITICAL(&lock);
  const bool loaded = nvsLoaded;
  portEXIT_CRITICAL(&lock);
  if (loaded) return;

  NvsRecord rec{};
  bool present = false;
  Preferences prefs;
  if (prefs.begin(NVS_SPACE, /*readOnly=*/true)) {
    present = prefs.getBytesLength(NVS_KEY) == sizeof(rec) &&
              prefs.getBytes(NVS_KEY, &rec, sizeof(rec)) == sizeof(rec) && rec.version == NVS_VERSION;
    prefs.end();
  }
  portENTER_CRITICAL(&lock);
  if (!nvsLoaded) {
    nvsLoaded = true;
    nvsPresent = present;
    if (present) nvsRecord = rec;
  }
  portEXIT_CRITICAL(&lock);
}

bool copyRecord(NvsRecord& out) {
  load();
  portENTER_CRITICAL(&lock);
  const bool present = nvsPresent;
  if (present) out = nvsRecord;
  portEXIT_CRITICAL(&lock);
  return present;
}

void publishRecord(const NvsRecord* rec) {
  portENTER_CRITICAL(&lock);
  nvsLoaded = true;
  nvsPresent = rec != nullptr;
  nvsVoidSeen = false;
  if (rec) nvsRecord = *rec;
  portEXIT_CRITICAL(&lock);
}

// Main task only. Drops the NVS record and the RAM copy, so a void record stays void.
void dropNvs() {
  publishRecord(nullptr);
  Preferences prefs;
  if (!prefs.begin(NVS_SPACE, /*readOnly=*/true)) return;
  const bool exists = prefs.isKey(NVS_KEY);
  prefs.end();
  if (!exists || !prefs.begin(NVS_SPACE, /*readOnly=*/false)) return;
  prefs.remove(NVS_KEY);
  prefs.end();
}

enum class Check : uint8_t { VALID, VOID, UNKNOWN };

// Whether the record still holds. UNKNOWN: a step is under way or the chip has no reading to measure against.
Check check(const NvsRecord& rec, int64_t& chip) {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (snapshot.stepping) return Check::UNKNOWN;
  // Same span: only the step generation it was set in. A new span (power loss): only while SNTP has not set the clock.
  const bool valid = rec.span == snapshot.span ? rec.stepGeneration == snapshot.generation : !snapshot.trusted;
  if (!valid) return Check::VOID;
  if (!timeState::chipEpoch(chip)) return Check::UNKNOWN;
  return chip < rec.chipAtSet ? Check::VOID : Check::VALID;  // a chip reading earlier than at the set: set back
}

// Read-only: a void record only returns false, and asks poll() to remove it.
bool nvsNow(int64_t& out, NvsRecord& rec) {
  if (!copyRecord(rec)) return false;
  int64_t chip = 0;
  const Check state = check(rec, chip);
  if (state == Check::VOID) {
    portENTER_CRITICAL(&lock);
    if (nvsPresent && nvsRecord.offsetGeneration == rec.offsetGeneration) {  // not a newer store()
      nvsVoidSeen = true;
      nvsPresent = false;
    }
    portEXIT_CRITICAL(&lock);
  }
  if (state != Check::VALID) return false;
  out = chip + rec.offset;
  return true;
}
}  // namespace

Set store(const int64_t utc, uint32_t& offsetGeneration) {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (snapshot.trusted || snapshot.stepping || utc < MIN_PLAUSIBLE || utc >= MAX_PLAUSIBLE) return Set::REJECTED;
  const uint32_t generation = timeSource::nextManualGeneration();

  int64_t chip = 0;
  if (timeState::chipEpoch(chip)) {
    NvsRecord rec{};
    rec.version = NVS_VERSION;
    rec.span = snapshot.span;
    rec.stepGeneration = snapshot.generation;
    rec.offsetGeneration = generation;
    rec.offset = utc - chip;
    rec.chipAtSet = chip;
    Preferences prefs;
    if (!prefs.begin(NVS_SPACE, /*readOnly=*/false)) return Set::FAILED;
    const bool stored = prefs.putBytes(NVS_KEY, &rec, sizeof(rec)) == sizeof(rec);
    prefs.end();
    if (!stored) return Set::FAILED;
    publishRecord(&rec);
    timeSource::clearManual();
    offsetGeneration = generation;
    return Set::SET;
  }

  if (!timeSource::setManual(utc - timeState::rawTime(), generation, snapshot.generation)) return Set::REJECTED;
  dropNvs();  // an older chip-relative record must not outlive this one
  offsetGeneration = generation;
  return Set::SET;
}

void poll() {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (snapshot.stepping) return;
  portENTER_CRITICAL(&lock);
  const bool voidSeen = nvsVoidSeen;
  portEXIT_CRITICAL(&lock);
  if (snapshot.generation == polledGeneration && !voidSeen) return;
  polledGeneration = snapshot.generation;

  NvsRecord rec{};
  load();
  portENTER_CRITICAL(&lock);
  const bool present = nvsPresent || voidSeen;
  rec = nvsRecord;
  portEXIT_CRITICAL(&lock);
  if (!present) return;
  int64_t chip = 0;
  if (voidSeen || check(rec, chip) == Check::VOID) dropNvs();
}

bool now(int64_t& out) {
  const timeSource::Snapshot before = timeSource::snapshot();
  timeSource::Manual manual;
  if (timeSource::manual(manual)) {
    const int64_t raw = timeState::rawTime();
    const timeSource::Snapshot after = timeSource::snapshot();
    if (after.stepping || after.generation != before.generation) return false;  // a step moved the clock under the read
    out = raw + manual.offset;
    return true;
  }
  NvsRecord rec{};
  return nvsNow(out, rec);
}

bool rawOffset(int64_t& offset, uint32_t& offsetGeneration) {
  timeSource::Manual manual;
  if (timeSource::manual(manual)) {
    offset = manual.offset;
    offsetGeneration = manual.offsetGeneration;
    return true;
  }
  int64_t manualNow = 0;
  NvsRecord rec{};
  if (!nvsNow(manualNow, rec)) return false;
  offset = manualNow - timeState::rawTime();
  offsetGeneration = rec.offsetGeneration;
  return true;
}

namespace detail {
void reset() {
  portENTER_CRITICAL(&lock);
  nvsLoaded = false;
  nvsPresent = false;
  nvsVoidSeen = false;
  portEXIT_CRITICAL(&lock);
  polledGeneration = UINT32_MAX;
}
}  // namespace detail

}  // namespace manualClock

#endif
