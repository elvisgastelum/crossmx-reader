#if CROSSMX_READING_STATS

#include "HeldSessions.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Utf8.h>
#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "readingstats/PageSidecar.h"
#include "readingstats/SessionLogReader.h"
#include "sync/ReadingSessionLog.h"

namespace heldSessions {
namespace {

constexpr uint8_t MAGIC[4] = {'R', 'S', 'H', 'D'};
constexpr size_t FIXED_BYTES = 87;
constexpr size_t MAX_PAYLOAD = FIXED_BYTES + 1 + MAX_TITLE_BYTES + 2 + MAX_PATH_BYTES;
constexpr size_t FRAME_MAX = 2 + MAX_PAYLOAD + 4;
constexpr int64_t MIN_DATED = 946684800;   // 2000-01-01, the session log's floor
constexpr int64_t MAX_DATED = UINT32_MAX;  // what PageSidecar can store
constexpr uint16_t MAX_BP = 10000;

uint32_t crc32(const uint8_t* data, const size_t size) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

// Little-endian cursors over a byte buffer.
struct Put {
  uint8_t* out;
  size_t at = 0;
  void u8(const uint8_t v) { out[at++] = v; }
  void u16(const uint16_t v) {
    u8(static_cast<uint8_t>(v));
    u8(static_cast<uint8_t>(v >> 8));
  }
  void u32(const uint32_t v) {
    u16(static_cast<uint16_t>(v));
    u16(static_cast<uint16_t>(v >> 16));
  }
  void u64(const uint64_t v) {
    u32(static_cast<uint32_t>(v));
    u32(static_cast<uint32_t>(v >> 32));
  }
  void bytes(const void* data, const size_t size) {
    std::memcpy(out + at, data, size);
    at += size;
  }
};

struct Get {
  const uint8_t* in;
  size_t size;
  size_t at = 0;
  bool ok = true;
  bool need(const size_t n) {
    if (!ok || size - at < n) ok = false;
    return ok;
  }
  uint8_t u8() { return need(1) ? in[at++] : 0; }
  uint16_t u16() {
    const uint16_t low = u8();
    return static_cast<uint16_t>(low | uint16_t{u8()} << 8);
  }
  uint32_t u32() {
    const uint32_t low = u16();
    return low | uint32_t{u16()} << 16;
  }
  uint64_t u64() {
    const uint64_t low = u32();
    return low | uint64_t{u32()} << 32;
  }
  void bytes(void* out, const size_t n) {
    if (!need(n)) return;
    std::memcpy(out, in + at, n);
    at += n;
  }
};

// Writes the whole frame (length, payload, CRC) for held into out; returns its size.
size_t encode(const Held& held, uint8_t* out) {
  const size_t titleLength =
      static_cast<size_t>(utf8SafeTruncateBuffer(held.title, static_cast<int>(strnlen(held.title, MAX_TITLE_BYTES))));
  const size_t pathLength = strnlen(held.path, MAX_PATH_BYTES + 1) > MAX_PATH_BYTES ? 0 : strlen(held.path);
  Put put{out + 2};
  put.u64(static_cast<uint64_t>(held.rawStart));
  put.u32(held.span);
  put.u32(held.generation);
  put.u64(static_cast<uint64_t>(held.rawEnd));
  put.u32(held.seconds);
  put.u16(held.pages);
  put.u16(std::min(held.startBp, MAX_BP));
  put.u16(std::min(held.endBp, MAX_BP));
  put.u64(static_cast<uint64_t>(held.manualStart));
  put.u32(held.manualGeneration);
  put.u64(static_cast<uint64_t>(held.datedStart));
  put.u8(held.hasPluginDoc ? 1 : 0);
  put.bytes(held.logDoc, DOC_BYTES);
  put.bytes(held.pluginDoc, DOC_BYTES);
  put.u8(static_cast<uint8_t>(titleLength));
  put.bytes(held.title, titleLength);
  put.u16(static_cast<uint16_t>(pathLength));
  put.bytes(held.path, pathLength);
  const auto length = static_cast<uint16_t>(put.at);
  out[0] = static_cast<uint8_t>(length);
  out[1] = static_cast<uint8_t>(length >> 8);
  const uint32_t crc = crc32(out + 2, length);
  Put tail{out + 2 + length};
  tail.u32(crc);
  return size_t{2} + length + 4;
}

// False for a payload that is not exactly a record this version writes.
bool decode(const uint8_t* payload, const size_t size, Held& held) {
  Get get{payload, size};
  held = Held{};
  held.rawStart = static_cast<int64_t>(get.u64());
  held.span = get.u32();
  held.generation = get.u32();
  held.rawEnd = static_cast<int64_t>(get.u64());
  held.seconds = get.u32();
  held.pages = get.u16();
  held.startBp = get.u16();
  held.endBp = get.u16();
  held.manualStart = static_cast<int64_t>(get.u64());
  held.manualGeneration = get.u32();
  held.datedStart = static_cast<int64_t>(get.u64());
  held.hasPluginDoc = (get.u8() & 1) != 0;
  get.bytes(held.logDoc, DOC_BYTES);
  get.bytes(held.pluginDoc, DOC_BYTES);
  const size_t titleLength = get.u8();
  if (titleLength > MAX_TITLE_BYTES) return false;
  get.bytes(held.title, titleLength);
  const size_t pathLength = get.u16();
  if (pathLength > MAX_PATH_BYTES) return false;
  get.bytes(held.path, pathLength);
  return get.ok && get.at == size && held.rawStart > 0;
}

// One heap block per call: a Held and two frames, kept off the small task stack.
struct Work {
  Held held;
  uint8_t frame[FRAME_MAX];  // the frame the walk last read
  uint8_t out[FRAME_MAX];    // a frame being written
  size_t extent = 0;         // bytes of the frame in `frame`
};

enum class Status : uint8_t {
  OK,       // a header and maybe records
  EMPTY,    // no bytes, or a header cut short by a power loss: nothing stored yet
  MISSING,  // no file
  UNKNOWN,  // our magic but another version: not ours to touch
  FOREIGN,  // not our magic: something else wrote this name
  IO,       // could not be read
};

void headerBytes(uint8_t out[HEADER_SIZE]) {
  std::memcpy(out, MAGIC, sizeof(MAGIC));
  out[4] = VERSION;
}

Status checkHeader(HalFile& file, const size_t size) {
  if (size == 0) return Status::EMPTY;
  uint8_t found[HEADER_SIZE] = {};
  const size_t want = std::min(size, HEADER_SIZE);
  if (!file.seek(0) || file.read(found, want) != static_cast<int>(want)) return Status::IO;
  if (std::memcmp(found, MAGIC, std::min(want, sizeof(MAGIC))) != 0) return Status::FOREIGN;
  if (size < HEADER_SIZE) return Status::EMPTY;
  return found[4] == VERSION ? Status::OK : Status::UNKNOWN;
}

// A cut between the two moves of Storage.replaceFile leaves only the .bak, which is the file. A .bak
// beside a file is what a cut after the second move leaves: the file is the new one, whole.
void restoreBackup() {
  if (Storage.exists(PATH)) {
    if (Storage.exists(BACKUP_PATH)) Storage.remove(BACKUP_PATH);
  } else if (Storage.exists(BACKUP_PATH) && !Storage.rename(BACKUP_PATH, PATH)) {
    LOG_ERR("RSH", "Failed to restore the held sessions backup");
  }
}

// A file under our name with another magic is not a held sessions file and nothing here can read it.
// It is moved aside, not deleted, so the store starts over instead of failing on every call.
bool quarantine(const char* path) {
  LOG_ERR("RSH", "Held sessions file is not ours: moved aside");
  Storage.remove(BAD_PATH);
  return Storage.rename(path, BAD_PATH);
}

// Opens the file for reading. On OK or EMPTY, file is open and size is set.
Status openForRead(HalFile& file, size_t& size) {
  restoreBackup();
  const char* path = Storage.exists(PATH) ? PATH : (Storage.exists(BACKUP_PATH) ? BACKUP_PATH : nullptr);
  if (!path) return Status::MISSING;
  file = Storage.open(path);
  if (!file) return Status::IO;
  size = file.size();
  Status status = checkHeader(file, size);
  if (status == Status::OK || status == Status::EMPTY) return status;
  file.close();
  if (status == Status::FOREIGN) status = quarantine(path) ? Status::MISSING : Status::IO;
  return status;
}

struct Tail {
  size_t validEnd = HEADER_SIZE;  // where the last whole frame ends
  bool torn = false;              // nothing whole follows validEnd, but bytes do: a torn write or damage
  size_t skipped = 0;             // damaged stretches between whole frames
};

// Finds the first whole frame that starts at or after `from`: a length in range, then a payload that
// passes its CRC and decodes. A damaged length field must not hide the frames after it, and a CRC
// makes a false match not worth worrying about. Reads in chunks and reads a position as a frame only
// when its length could be one.
bool resync(HalFile& file, const size_t from, const size_t size, Work& work, size_t& found, bool& io) {
  constexpr size_t MIN_PAYLOAD = FIXED_BYTES + 1 + 2;
  uint8_t chunk[128];
  size_t at = from;
  while (size - std::min(at, size) >= 2) {
    const size_t count = std::min(sizeof(chunk), size - at);
    if (!file.seek(at) || file.read(chunk, count) != static_cast<int>(count)) {
      io = true;
      return false;
    }
    for (size_t i = 0; i + 1 < count; ++i) {
      const size_t length = chunk[i] | size_t{chunk[i + 1]} << 8;
      const size_t position = at + i;
      if (length < MIN_PAYLOAD || length > MAX_PAYLOAD || size - position < 2 + length + 4) continue;
      if (!file.seek(position + 2) || file.read(work.frame + 2, length + 4) != static_cast<int>(length + 4)) {
        io = true;
        return false;
      }
      Get crc{work.frame + 2 + length, 4};
      if (crc32(work.frame + 2, length) == crc.u32() && decode(work.frame + 2, length, work.held)) {
        found = position;
        return true;
      }
    }
    at += count - 1;
  }
  return false;
}

// Reads the frames after the header. visit(held) returns false to stop. False on a read error.
// A frame that is not whole is stepped over to the next whole one, wherever that is. When none follows,
// what is left is a torn tail or damage with nothing worth keeping in it, and tail.torn says so.
template <class F>
bool walk(HalFile& file, const size_t size, Work& work, Tail& tail, F&& visit) {
  tail = Tail{};
  size_t at = HEADER_SIZE;
  while (at < size) {
    if (size - at < 2) {
      tail.torn = true;
      return true;
    }
    if (!file.seek(at) || file.read(work.frame, 2) != 2) return false;
    const size_t length = work.frame[0] | size_t{work.frame[1]} << 8;
    const size_t extent = 2 + length + 4;
    bool whole = false;
    if (length >= 1 && length <= MAX_PAYLOAD && size - at >= extent) {
      if (file.read(work.frame + 2, length + 4) != static_cast<int>(length + 4)) return false;
      Get crc{work.frame + 2 + length, 4};
      whole = crc32(work.frame + 2, length) == crc.u32() && decode(work.frame + 2, length, work.held);
    }
    if (!whole) {
      size_t next = 0;
      bool io = false;
      if (!resync(file, at + 1, size, work, next, io)) {
        if (io) return false;
        tail.torn = true;
        return true;
      }
      ++tail.skipped;
      at = next;
      continue;
    }
    work.extent = extent;
    at += extent;
    tail.validEnd = at;
    if (!visit(work.held)) return true;
  }
  return true;
}

bool sameKey(const Held& a, const Held& b) { return a.span == b.span && a.rawStart == b.rawStart; }

enum class Edit : uint8_t { KEEP, CHANGED, DROP };

// Copies the file to a temp file through edit(), then moves the temp over it. Nothing is replaced when
// no record changes. False leaves the stored file as it was.
template <class F>
bool rewrite(F&& edit) {
  HalFile file;
  size_t size = 0;
  const Status status = openForRead(file, size);
  if (status == Status::MISSING || status == Status::EMPTY) {
    if (status == Status::EMPTY) file.close();
    return true;
  }
  if (status != Status::OK) return false;
  auto work = makeUniqueNoThrow<Work>();
  if (!work) {
    file.close();
    return false;
  }
  Storage.remove(TEMP_PATH);
  HalFile temp = Storage.open(TEMP_PATH, O_RDWR | O_CREAT | O_TRUNC);
  if (!temp) {
    file.close();
    LOG_ERR("RSH", "Failed to open the held sessions temp file");
    return false;
  }
  uint8_t header[HEADER_SIZE];
  headerBytes(header);
  bool ok = temp.write(header, HEADER_SIZE) == HEADER_SIZE;
  bool changed = false;
  bool wrote = true;
  Tail tail;
  Work& w = *work;
  const bool walked = ok && walk(file, size, w, tail, [&](Held& held) {
                        const Edit result = edit(held);
                        if (result == Edit::DROP) {
                          changed = true;
                          return true;
                        }
                        const uint8_t* frame = w.frame;
                        size_t length = w.extent;
                        if (result == Edit::CHANGED) {
                          changed = true;
                          length = encode(held, w.out);
                          frame = w.out;
                        }
                        wrote = temp.write(frame, length) == length;
                        return wrote;
                      });
  ok = ok && walked && wrote;
  file.close();
  // A torn tail or a damaged stretch is not carried over.
  if (tail.skipped > 0 || tail.torn) changed = true;
  ok = temp.close() && ok;
  if (!ok || !changed) {
    Storage.remove(TEMP_PATH);
    if (!ok) LOG_ERR("RSH", "Failed to rewrite the held sessions");
    return ok;
  }
  if (!Storage.replaceFile(TEMP_PATH, PATH)) {
    Storage.remove(TEMP_PATH);
    LOG_ERR("RSH", "Failed to replace the held sessions file");
    return false;
  }
  return true;
}

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void docToHex(const uint8_t doc[DOC_BYTES], char out[2 * DOC_BYTES + 1]) {
  for (size_t i = 0; i < DOC_BYTES; ++i) snprintf(out + 2 * i, 3, "%02x", doc[i]);
}

// One record of a commit() batch.
struct Entry {
  int64_t rawStart;
  int64_t dated;
  uint32_t span;
  uint8_t doc[DOC_BYTES];
  bool inLog;
  bool done;
};

Entry* findEntry(Entry* entries, const size_t count, const Held& held) {
  for (size_t i = 0; i < count; ++i) {
    if (entries[i].span == held.span && entries[i].rawStart == held.rawStart) return &entries[i];
  }
  return nullptr;
}

// Ends an unfinished last line of the session log, as readingSessionLog::append does before its own
// line. A line that was written whole but for its newline then counts as a line, and is found.
bool endLogLine() {
  if (!Storage.exists(SessionLogReader::LOG_PATH)) return true;
  HalFile file = Storage.open(SessionLogReader::LOG_PATH, O_RDWR | O_APPEND);
  if (!file) return false;
  const size_t size = file.size();
  char last = '\n';
  bool ok = size == 0 || (file.seek(size - 1) && file.read(&last, 1) == 1);
  if (ok && last != '\n') {
    char newline = '\n';
    ok = file.write(&newline, 1) == 1;
  }
  return file.close() && ok;
}

// Marks the entries whose line is already in the session log. False when the log cannot be read to its
// end: a line appended twice would count the session twice, so the caller must not go on.
bool markInLog(Entry* entries, const size_t count) {
  if (!endLogLine()) return false;
  SessionLogReader reader;
  if (!reader.open(0)) return false;
  SessionLogReader::Session session;
  char wanted[2 * DOC_BYTES + 1];
  size_t open = count;
  while (open > 0 && reader.next(session)) {
    for (size_t i = 0; i < count; ++i) {
      if (entries[i].inLog || entries[i].dated != session.start) continue;
      docToHex(entries[i].doc, wanted);
      if (strcasecmp(wanted, session.doc) != 0) continue;
      entries[i].inLog = true;
      --open;
    }
  }
  return open == 0 || !reader.failed();
}

bool validDated(const int64_t start) { return start >= MIN_DATED && start <= MAX_DATED; }

}  // namespace

bool docFromHex(const char* hex, uint8_t out[DOC_BYTES]) {
  if (!hex || strlen(hex) != 2 * DOC_BYTES) return false;
  uint8_t bytes[DOC_BYTES];
  for (size_t i = 0; i < DOC_BYTES; ++i) {
    const int high = hexValue(hex[2 * i]);
    const int low = hexValue(hex[2 * i + 1]);
    if (high < 0 || low < 0) return false;
    bytes[i] = static_cast<uint8_t>(high << 4 | low);
  }
  std::memcpy(out, bytes, DOC_BYTES);
  return true;
}

Added append(const Held& held) {
  if (held.rawStart <= 0) return Added::REJECTED;
  auto work = makeUniqueNoThrow<Work>();
  if (!work) return Added::FAILED;
  Work& w = *work;
  const size_t length = encode(held, w.out);

  restoreBackup();
  // Records only the .bak holds must not be hidden behind a new, empty file.
  if (!Storage.exists(PATH) && Storage.exists(BACKUP_PATH)) return Added::FAILED;
  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_RDWR | O_CREAT);
  if (!file) {
    LOG_ERR("RSH", "Failed to open the held sessions");
    return Added::FAILED;
  }
  size_t size = file.size();
  Status status = checkHeader(file, size);
  if (status == Status::FOREIGN) {
    file.close();
    if (!quarantine(PATH)) return Added::FAILED;
    file = Storage.open(PATH, O_RDWR | O_CREAT);
    if (!file) return Added::FAILED;
    size = 0;
    status = Status::EMPTY;
  }
  if (status == Status::UNKNOWN) {
    file.close();
    LOG_ERR("RSH", "Held sessions file has another version: left as it is");
    return Added::REJECTED;
  }
  if (status == Status::IO) {
    file.close();
    return Added::FAILED;
  }
  size_t end = HEADER_SIZE;
  if (status == Status::EMPTY) {
    // New, or a header cut short by a power loss.
    uint8_t header[HEADER_SIZE];
    headerBytes(header);
    if (!file.truncate(0) || !file.seek(0) || file.write(header, HEADER_SIZE) != HEADER_SIZE) {
      file.close();
      return Added::FAILED;
    }
  } else {
    Tail tail;
    bool duplicate = false;
    if (!walk(file, size, w, tail, [&](const Held& stored) {
          duplicate = sameKey(stored, held);
          return !duplicate;
        })) {
      file.close();
      return Added::FAILED;
    }
    if (duplicate) {
      file.close();
      return Added::DUPLICATE;
    }
    end = tail.validEnd;
    // What follows the last whole record is a torn write or damage: cut it off, or it would hide the next record.
    if (end != size && !file.truncate(end)) {
      file.close();
      return Added::FAILED;
    }
  }
  bool ok = file.seek(end) && file.write(w.out, length) == length;
  if (!ok) file.truncate(end);
  ok = file.close() && ok;
  if (!ok) LOG_ERR("RSH", "Failed to append a held session");
  return ok ? Added::ADDED : Added::FAILED;
}

bool forEach(const Visit visit, void* context) {
  HalFile file;
  size_t size = 0;
  const Status status = openForRead(file, size);
  if (status == Status::MISSING) return true;
  if (status == Status::EMPTY) {
    file.close();
    return true;
  }
  if (status != Status::OK) return false;
  auto work = makeUniqueNoThrow<Work>();
  if (!work) {
    file.close();
    return false;
  }
  Tail tail;
  const bool ok = walk(file, size, *work, tail, [&](const Held& held) { return visit(context, held); });
  file.close();
  return ok;
}

size_t count() {
  size_t total = 0;
  const bool ok = forEach(
      [](void* context, const Held&) {
        ++*static_cast<size_t*>(context);
        return true;
      },
      &total);
  return ok ? total : 0;
}

bool findPages(const int64_t start, uint16_t& pages) {
  if (start <= 0) return false;
  struct Search {
    int64_t start;
    uint16_t pages = 0;
    bool found = false;
  } search{start};
  const bool ok = forEach(
      [](void* context, const Held& held) {
        auto& s = *static_cast<Search*>(context);
        if (held.datedStart == s.start || held.manualStart == s.start) {
          s.pages = held.pages;
          s.found = true;
        }
        return true;
      },
      &search);
  if (ok && search.found) pages = search.pages;
  return ok && search.found;
}

bool applyManualOffset(const int64_t offsetSeconds, const uint32_t generation) {
  return rewrite([&](Held& held) {
    if (held.datedStart != 0) return Edit::KEEP;
    const int64_t start = held.rawStart + offsetSeconds;
    const int64_t manual = start > 0 ? start : 0;
    if (held.manualStart == manual && held.manualGeneration == generation) return Edit::KEEP;
    held.manualStart = manual;
    held.manualGeneration = generation;
    return Edit::CHANGED;
  });
}

bool applyManualStarts(const DateFn start, void* const context, const uint32_t generation) {
  return rewrite([&](Held& held) {
    int64_t chosen = 0;
    if (held.datedStart != 0 || !start(context, held, chosen)) return Edit::KEEP;
    const int64_t manual = chosen > 0 ? chosen : 0;
    if (held.manualStart == manual && held.manualGeneration == generation) return Edit::KEEP;
    held.manualStart = manual;
    held.manualGeneration = generation;
    return Edit::CHANGED;
  });
}

Commit commit(const DateFn date, void* context, const PublishedFn published, void* const publishedContext) {
  Commit result;
  auto batch = makeUniqueNoThrow<Entry[]>(MAX_BATCH);
  if (!batch) {
    result.ok = false;
    return result;
  }
  Entry* entries = batch.get();

  // 1. The batch: records already dated come first by file order, like the ones date() accepts now.
  size_t count = 0;
  bool needMark = false;
  struct Choose {
    DateFn date;
    void* context;
    Entry* entries;
    size_t* count;
    bool* needMark;
  } choose{date, context, entries, &count, &needMark};
  const bool listed = forEach(
      [](void* raw, const Held& held) {
        auto& c = *static_cast<Choose*>(raw);
        if (*c.count == MAX_BATCH) return false;
        int64_t dated = held.datedStart;
        if (dated == 0) {
          if (!c.date || !c.date(c.context, held, dated) || !validDated(dated)) return true;
          *c.needMark = true;
        }
        Entry& entry = c.entries[(*c.count)++];
        entry = Entry{held.rawStart, dated, held.span, {}, false, false};
        std::memcpy(entry.doc, held.logDoc, DOC_BYTES);
        return true;
      },
      &choose);
  if (!listed) {
    result.ok = false;
    return result;
  }
  result.more = count == MAX_BATCH;
  if (count == 0) return result;

  // 2. One rewrite stores the dated starts. A record dated earlier keeps its start.
  if (needMark) {
    const bool marked = rewrite([&](Held& held) {
      if (held.datedStart != 0) return Edit::KEEP;
      const Entry* entry = findEntry(entries, count, held);
      if (!entry) return Edit::KEEP;
      held.datedStart = entry->dated;
      return Edit::CHANGED;
    });
    if (!marked) {
      result.ok = false;
      result.more = false;
      return result;
    }
  }

  // 3. Sidecar line, then log line, for each record, each only when it is not there yet.
  if (!markInLog(entries, count)) {
    result.ok = false;
    result.more = false;
    return result;
  }
  struct Publish {
    Entry* entries;
    size_t count;
    bool ok;
    PublishedFn published;
    void* publishedContext;
  } publish{entries, count, true, published, publishedContext};
  const bool read = forEach(
      [](void* raw, const Held& held) {
        auto& p = *static_cast<Publish*>(raw);
        Entry* entry = findEntry(p.entries, p.count, held);
        if (!entry || held.datedStart != entry->dated) return true;
        uint16_t stored = 0;
        // A record that cannot be published stays held and does not hold up the ones after it.
        if (!PageSidecar::find(entry->dated, stored) && !PageSidecar::append(entry->dated, held.pages)) {
          p.ok = false;
          return true;
        }
        if (!entry->inLog) {
          char doc[2 * DOC_BYTES + 1];
          docToHex(held.logDoc, doc);
          if (!readingSessionLog::append(doc, held.path, held.title, entry->dated, false, held.seconds, held.startBp,
                                         held.endBp)) {
            p.ok = false;
            return true;
          }
          if (p.published) p.published(p.publishedContext, held, entry->dated);
        }
        entry->done = true;
        return true;
      },
      &publish);
  result.ok = read && publish.ok;

  // 4. One rewrite drops what was published.
  size_t done = 0;
  for (size_t i = 0; i < count; ++i) done += entries[i].done ? 1 : 0;
  if (done > 0) {
    const bool cleared = rewrite([&](Held& held) {
      const Entry* entry = findEntry(entries, count, held);
      return entry && entry->done ? Edit::DROP : Edit::KEEP;
    });
    if (cleared) {
      result.published = static_cast<uint16_t>(done);
    } else {
      result.ok = false;
    }
  }
  if (!result.ok) result.more = false;
  return result;
}

}  // namespace heldSessions

#endif
