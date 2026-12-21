#if CROSSMX_READING_STATS

#include "ManualClock.h"

#include <Arduino.h>
#include <Logging.h>
#include <Preferences.h>

#include "TimeSource.h"
#include "TimeState.h"

namespace manualClock {

namespace {
constexpr char NVS_SPACE[] = "rsmanual";
constexpr char NVS_KEY[] = "rec";
constexpr char GEN_KEY[] = "gen";
constexpr char RESULT_KEY[] = "res";

constexpr uint8_t PHASE_ACTIVE = 0;   // the offset applies while it holds; an old record's padding byte reads as this
constexpr uint8_t PHASE_CHECKED = 1;  // the check is done; the offset is never applied, the chip write is still due

// The NVS offset, written with one key so a power cut leaves the old record or the new one.
struct NvsRecord {
  uint8_t version;
  uint8_t phase;
  uint8_t pad[2];
  uint32_t span;
  uint32_t stepGeneration;
  uint32_t offsetGeneration;
  int64_t offset;     // manual UTC minus the chip reading at the set
  int64_t chipAtSet;  // the chip reading at the set; a chip reading earlier than this stops the offset
};
static_assert(sizeof(NvsRecord) == 32, "NvsRecord is stored as is");
constexpr uint8_t NVS_VERSION = 1;

// The last check result, one key. `at` is the network time of the check, 0 while PENDING.
struct CheckRecord {
  uint8_t version;
  uint8_t outcome;
  uint8_t pad[2];
  uint32_t offsetGeneration;
  int64_t diff;
  int64_t at;
};
static_assert(sizeof(CheckRecord) == 24, "CheckRecord is stored as is");
constexpr uint8_t CHECK_VERSION = 1;

// The RAM copy of the NVS record, read once per boot. The render task reads it, the main task writes it: every
// access copies the struct in or out under `lock`; NVS I/O never runs inside it.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
NvsRecord nvsRecord;
bool nvsLoaded = false;
bool nvsPresent = false;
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
  if (rec) nvsRecord = *rec;
  portEXIT_CRITICAL(&lock);
}

// Main task only. Drops the NVS record and the RAM copy.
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

bool storeResult(const CheckRecord& result) {
  Preferences prefs;
  if (!prefs.begin(NVS_SPACE, /*readOnly=*/false)) return false;
  const bool stored = prefs.putBytes(RESULT_KEY, &result, sizeof(result)) == sizeof(result);
  prefs.end();
  return stored;
}

Outcome outcomeFor(const int64_t diff) {
  return (diff <= CHECK_TOLERANCE_S && diff >= -CHECK_TOLERANCE_S) ? Outcome::ACCEPTED : Outcome::CORRECTED;
}

// Whether the NVS offset applies now. Never writes: a record that does not hold waits for its check.
bool nvsNow(int64_t& out, NvsRecord& rec) {
  if (!copyRecord(rec) || rec.phase != PHASE_ACTIVE) return false;
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (snapshot.stepping) return false;
  // Same span: only the step generation it was set in. A new span (power loss): only while SNTP has not set the clock.
  const bool valid = rec.span == snapshot.span ? rec.stepGeneration == snapshot.generation : !snapshot.synced;
  int64_t chip = 0;
  if (!valid || !timeState::chipEpoch(chip) || chip < rec.chipAtSet) return false;  // earlier than at the set: set back
  out = chip + rec.offset;
  return true;
}

bool activeNvsRecord(NvsRecord& rec) { return copyRecord(rec) && rec.phase == PHASE_ACTIVE; }
}  // namespace

Set store(const int64_t utc, uint32_t& offsetGeneration) {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (snapshot.trustedAt(timeState::rawTime()) || snapshot.stepping || !timeState::plausible(utc)) {
    return Set::REJECTED;
  }
  const uint32_t generation = timeSource::nextId(NVS_SPACE, GEN_KEY);
  const CheckRecord pending{CHECK_VERSION, static_cast<uint8_t>(Outcome::PENDING), {}, generation, 0, 0};

  int64_t chip = 0;
  if (timeState::chipEpoch(chip)) {
    NvsRecord rec{};
    rec.version = NVS_VERSION;
    rec.phase = PHASE_ACTIVE;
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
    if (!storeResult(pending)) LOG_ERR("MCLK", "Check result not stored");
    offsetGeneration = generation;
    return Set::SET;
  }

  if (!timeSource::setManual(utc - timeState::rawTime(), generation, snapshot.generation)) return Set::REJECTED;
  dropNvs();  // an older chip-relative record must not outlive this one
  if (!storeResult(pending)) LOG_ERR("MCLK", "Check result not stored");
  offsetGeneration = generation;
  return Set::SET;
}

bool lastCheck(CheckResult& out) {
  CheckRecord rec{};
  Preferences prefs;
  if (!prefs.begin(NVS_SPACE, /*readOnly=*/true)) return false;
  const bool ok = prefs.getBytesLength(RESULT_KEY) == sizeof(rec) &&
                  prefs.getBytes(RESULT_KEY, &rec, sizeof(rec)) == sizeof(rec) && rec.version == CHECK_VERSION &&
                  rec.outcome <= static_cast<uint8_t>(Outcome::UNCHECKED);
  prefs.end();
  if (ok) out = CheckResult{static_cast<Outcome>(rec.outcome), rec.offsetGeneration, rec.diff, rec.at};
  return ok;
}

bool checkPending() {
  timeSource::Manual manual;
  if (timeSource::manualOfSpan(manual)) return true;
  NvsRecord rec{};
  return activeNvsRecord(rec);
}

bool checkAwaitsStep() {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (snapshot.stepping) return false;
  timeSource::Manual manual;
  if (timeSource::manualOfSpan(manual)) return manual.stepGeneration == snapshot.generation;
  NvsRecord rec{};
  return activeNvsRecord(rec) && rec.span == snapshot.span && rec.stepGeneration == snapshot.generation;
}

bool checkDue(Due& out) {
  const timeSource::Snapshot before = timeSource::snapshot();
  if (!before.synced || before.stepping) return false;

  timeSource::Manual manual;
  if (timeSource::manualOfSpan(manual)) {
    if (manual.stepGeneration == before.generation) return false;  // no step since the set
    // The step that followed the set: its `before` side is the manual clock's own time. A setting made before any
    // sync of this power-on is followed by the first step, which the span record keeps.
    timeSource::Step step = before.step;
    if (manual.stepGeneration != 0 && !timeSource::manualStep(manual.offsetGeneration, step)) {
      out = Due{manual.offsetGeneration, Outcome::UNCHECKED, 0, timeState::rawTime()};
      return true;
    }
    const int64_t diff = step.after - (step.before + manual.offset);
    out = Due{manual.offsetGeneration, outcomeFor(diff), diff, timeState::rawTime()};
    return true;
  }

  NvsRecord rec{};
  if (!activeNvsRecord(rec)) return false;
  if (rec.span == before.span && rec.stepGeneration == before.generation) return false;  // no step since the set
  int64_t chip = 0;
  const bool chipKnown = timeState::chipEpoch(chip);
  const int64_t raw = timeState::rawTime();
  const timeSource::Snapshot after = timeSource::snapshot();
  if (after.stepping || after.generation != before.generation) return false;  // the clock moved under the read
  if (!chipKnown || chip < rec.chipAtSet) {
    out = Due{rec.offsetGeneration, Outcome::UNCHECKED, 0, raw};
    return true;
  }
  const int64_t diff = raw - (chip + rec.offset);
  out = Due{rec.offsetGeneration, outcomeFor(diff), diff, raw};
  return true;
}

void finishCheck(const Due& due) {
  const CheckRecord result{CHECK_VERSION, static_cast<uint8_t>(due.outcome), {}, due.offsetGeneration, due.diff,
                           due.networkNow};
  if (!storeResult(result)) LOG_ERR("MCLK", "Check result not stored");

  timeSource::Manual manual;
  if (timeSource::manualOfSpan(manual) && manual.offsetGeneration == due.offsetGeneration) {
    timeSource::clearManual();
    return;
  }
  NvsRecord rec{};
  if (!activeNvsRecord(rec) || rec.offsetGeneration != due.offsetGeneration) return;
  rec.phase = PHASE_CHECKED;
  // Published only once stored: the chip is written only while NVS says CHECKED, so a reboot never finds an
  // ACTIVE record over a written chip. On failure the record stays ACTIVE (not applied after a step) and the
  // next dating run checks again.
  Preferences prefs;
  const bool stored =
      prefs.begin(NVS_SPACE, /*readOnly=*/false) && prefs.putBytes(NVS_KEY, &rec, sizeof(rec)) == sizeof(rec);
  prefs.end();
  if (stored) {
    publishRecord(&rec);
  } else {
    LOG_ERR("MCLK", "Checked phase not stored");
  }
}

bool chipOverridden() {
  NvsRecord rec{};
  return copyRecord(rec);
}

bool chipSyncAllowed() { return !chipOverridden(); }

bool chipWriteDue() {
  NvsRecord rec{};
  return copyRecord(rec) && rec.phase == PHASE_CHECKED;
}

void chipWritten() { dropNvs(); }

void poll() {
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  if (!snapshot.synced || snapshot.stepping || snapshot.generation == polledGeneration) return;
  polledGeneration = snapshot.generation;
  if (checkPending()) return;

  CheckResult last{};
  if (!lastCheck(last) || last.outcome != Outcome::PENDING) return;
  // The setting was lost to a power loss before any check could run.
  const CheckRecord result{CHECK_VERSION,       static_cast<uint8_t>(Outcome::UNCHECKED), {}, last.offsetGeneration, 0,
                           timeState::rawTime()};
  if (!storeResult(result)) LOG_ERR("MCLK", "Check result not stored");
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

void begin() { load(); }

namespace detail {
void reset() {
  portENTER_CRITICAL(&lock);
  nvsLoaded = false;
  nvsPresent = false;
  portEXIT_CRITICAL(&lock);
  polledGeneration = UINT32_MAX;
}
}  // namespace detail

}  // namespace manualClock

#endif
