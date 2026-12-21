#if CROSSMX_READING_STATS

#include "StepLog.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>

#include "ClockPolicy.h"
#include "readingstats/held/HeldSessions.h"

namespace stepLog {

using timeSource::Correction;

namespace {

uint32_t crc32(const uint8_t* data, const size_t size) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

void put(uint8_t*& out, const uint64_t value, const size_t bytes) {
  for (size_t i = 0; i < bytes; ++i) *out++ = static_cast<uint8_t>(value >> (8 * i));
}

uint64_t get(const uint8_t*& in, const size_t bytes) {
  uint64_t value = 0;
  for (size_t i = 0; i < bytes; ++i) value |= uint64_t{*in++} << (8 * i);
  return value;
}

// False only when a file that is there could not be read.
bool loadFile(Corrections& out) {
  out.count = 0;
  // Storage.replaceFile moves the old file to .bak first; after a power cut between its moves the .bak is the log.
  const char* path = Storage.exists(PATH) ? PATH : (Storage.exists(BACKUP_PATH) ? BACKUP_PATH : nullptr);
  if (path == nullptr) return true;
  auto buffer = makeUniqueNoThrow<uint8_t[]>(MAX_FILE_SIZE);
  if (!buffer) return false;
  HalFile file = Storage.open(path);
  if (!file) return false;
  const size_t size = file.size();
  const bool sizeOk = size >= HEADER_SIZE + 4 && size <= MAX_FILE_SIZE;
  const bool read = !sizeOk || file.read(buffer.get(), size) == static_cast<int>(size);
  file.close();
  if (!read) return false;

  const uint8_t* in = buffer.get();
  const bool known =
      sizeOk && in[0] == VERSION && in[1] <= MAX_CORRECTIONS && size == HEADER_SIZE + in[1] * RECORD_SIZE + 4;
  if (known) {
    const uint8_t* stored = in + size - 4;
    if (get(stored, 4) == crc32(in, size - 4)) {
      const size_t count = in[1];
      in += HEADER_SIZE;
      for (size_t i = 0; i < count; ++i) {
        Correction& item = out.items[i];
        item.span = static_cast<uint32_t>(get(in, 4));
        item.generation = static_cast<uint32_t>(get(in, 4));
        item.previousSync = static_cast<int64_t>(get(in, 8));
        item.before = static_cast<int64_t>(get(in, 8));
        item.after = static_cast<int64_t>(get(in, 8));
      }
      out.count = count;
      return true;
    }
  }
  LOG_ERR("STEP", "Unknown or damaged correction file ignored");
  return true;
}

// Reads the queue, then the file, and returns the size of the queue in `queued`. The queue comes first: a save
// between the two reads moves corrections to the file, never out of sight.
bool loadAll(Corrections& out, size_t& queued) {
  out.count = 0;
  Correction* pending = out.items + MAX_CORRECTIONS;  // past what the file can fill, so it needs no stack
  queued = timeSource::pendingCorrections(pending);
  if (!loadFile(out)) return false;
  // A correction already in the file (a restart between the save and the drop) is not added twice.
  for (size_t i = 0; i < queued; ++i) {
    if (out.find(pending[i].span, pending[i].generation) == nullptr) out.items[out.count++] = pending[i];
  }
  return true;
}

struct Needs {
  const Corrections* log;
  bool needed[MAX_CORRECTIONS + timeSource::MAX_PENDING];
};

bool markNeeded(void* context, const heldSessions::Held& held) {
  Needs& needs = *static_cast<Needs*>(context);
  if (held.datedStart != 0) return true;
  if (const Correction* item = needs.log->find(held.span, held.generation)) {
    needs.needed[item - needs.log->items] = true;
  }
  return true;
}

void prune(Corrections& log) {
  Needs needs{&log, {}};
  // Unreadable held sessions: keep everything that fits.
  const bool known = heldSessions::forEach(markNeeded, &needs);
  const uint32_t span = timeSource::snapshot().span;
  size_t over = log.count > MAX_CORRECTIONS ? log.count - MAX_CORRECTIONS : 0;
  bool drop[MAX_CORRECTIONS + timeSource::MAX_PENDING] = {};
  for (size_t i = 0; known && i < log.count; ++i) {
    drop[i] = !needs.needed[i] && log.items[i].span != span;
    if (drop[i] && over > 0) --over;
  }
  // Still too many: the oldest that no held session needs, then the oldest.
  for (const bool evenNeeded : {false, true}) {
    for (size_t i = 0; over > 0 && i < log.count; ++i) {
      if (drop[i] || (needs.needed[i] && !evenNeeded)) continue;
      drop[i] = true;
      --over;
    }
  }
  size_t kept = 0;
  for (size_t i = 0; i < log.count; ++i) {
    if (!drop[i]) log.items[kept++] = log.items[i];
  }
  log.count = kept;
}

bool writeFile(const Corrections& log) {
  auto buffer = makeUniqueNoThrow<uint8_t[]>(MAX_FILE_SIZE);
  if (!buffer) return false;
  uint8_t* out = buffer.get();
  put(out, VERSION, 1);
  put(out, log.count, 1);
  put(out, 0, 2);
  for (size_t i = 0; i < log.count; ++i) {
    const Correction& item = log.items[i];
    put(out, item.span, 4);
    put(out, item.generation, 4);
    put(out, static_cast<uint64_t>(item.previousSync), 8);
    put(out, static_cast<uint64_t>(item.before), 8);
    put(out, static_cast<uint64_t>(item.after), 8);
  }
  put(out, crc32(buffer.get(), out - buffer.get()), 4);
  const size_t size = out - buffer.get();

  Storage.mkdir("/.crosspoint");
  // A cut inside an earlier replace left a .bak. Alone it is the log: take it back. Beside the file it is older, and
  // the next replace would restore it over the file.
  if (Storage.exists(BACKUP_PATH)) {
    const bool settled = Storage.exists(PATH) ? Storage.remove(BACKUP_PATH) : Storage.rename(BACKUP_PATH, PATH);
    if (!settled) return false;
  }
  HalFile file = Storage.open(TEMP_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool wrote = file.write(buffer.get(), size) == size;
  const bool closed = file.close();
  if (wrote && closed && Storage.replaceFile(TEMP_PATH, PATH)) return true;
  Storage.remove(TEMP_PATH);
  return false;
}

}  // namespace

const Correction* Corrections::find(const uint32_t span, const uint32_t generation) const {
  for (size_t i = 0; i < count; ++i) {
    if (items[i].span == span && items[i].generation == generation) return &items[i];
  }
  return nullptr;
}

bool load(Corrections& out) {
  out.count = 0;
  if (!clockPolicy::keepsClock()) return true;
  size_t queued = 0;
  return loadAll(out, queued);
}

bool save() {
  if (!clockPolicy::keepsClock()) return true;
  if (!timeSource::hasPendingCorrections()) return true;
  auto log = makeUniqueNoThrow<Corrections>();
  size_t queued = 0;
  if (!log || !loadAll(*log, queued)) return false;
  prune(*log);
  if (!writeFile(*log)) {
    LOG_ERR("STEP", "Corrections not saved");
    return false;
  }
  timeSource::dropCorrections(queued);
  return true;
}

int64_t correctedStart(const Correction& step, const int64_t raw) {
  const int64_t correction = step.after - step.before;
  const int64_t elapsed = step.before - step.previousSync;
  if (step.previousSync == 0 || elapsed <= 0) return raw + correction;
  return raw + correction * std::clamp<int64_t>(raw - step.previousSync, 0, elapsed) / elapsed;
}

}  // namespace stepLog

#endif
