#if CROSSMX_READING_STATS

#include "StatsPull.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <KOReaderSyncClient.h>
#include <Logging.h>
#include <Memory.h>
#include <strings.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

#include "StatsDeviceId.h"
#include "StatsSyncClient.h"
#include "StatsUploader.h"
#include "readingstats/SessionLogReader.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMath.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncRequest.h"

namespace {
using statsParsers::Activity;
using statsParsers::ActivityBook;
using statsParsers::BookActivity;
using statsParsers::BookTitle;
using statsParsers::DeviceBooks;
using statsParsers::DeviceDays;
using statsParsers::DeviceStats;
using statsParsers::Overview;
using statsParsers::Summary;
using Kind = StatsPull::Kind;
using Outcome = StatsSyncClient::Outcome;
using State = StatsPull::State;

// The payloads are these structs as they are in memory. A size change here means a layout
// change: bump StatsPull::VERSION, then update the size.
static_assert(std::is_trivially_copyable_v<Summary> && std::is_standard_layout_v<Summary>);
static_assert(std::is_trivially_copyable_v<Overview> && std::is_standard_layout_v<Overview>);
static_assert(std::is_trivially_copyable_v<Activity> && std::is_standard_layout_v<Activity>);
static_assert(std::is_trivially_copyable_v<BookActivity> && std::is_standard_layout_v<BookActivity>);
static_assert(std::is_trivially_copyable_v<DeviceStats> && std::is_standard_layout_v<DeviceStats>);
static_assert(std::is_trivially_copyable_v<DeviceBooks> && std::is_standard_layout_v<DeviceBooks>);
static_assert(std::is_trivially_copyable_v<DeviceDays> && std::is_standard_layout_v<DeviceDays>);
static_assert(std::is_trivially_copyable_v<BookTitle> && std::is_standard_layout_v<BookTitle>);
static_assert(sizeof(Summary) == 748, "Summary layout changed: bump StatsPull::VERSION");
static_assert(sizeof(Overview) == 100, "Overview layout changed: bump StatsPull::VERSION");
static_assert(sizeof(Activity) == 3084, "Activity layout changed: bump StatsPull::VERSION");
static_assert(sizeof(BookActivity) == 1388, "BookActivity layout changed: bump StatsPull::VERSION");
static_assert(sizeof(DeviceStats) == 472, "DeviceStats layout changed: bump StatsPull::VERSION");
static_assert(sizeof(DeviceBooks) == 5924, "DeviceBooks layout changed: bump StatsPull::VERSION");
static_assert(sizeof(DeviceDays) == 1004, "DeviceDays layout changed: bump StatsPull::VERSION");
static_assert(sizeof(BookTitle) == 172, "BookTitle layout changed: bump StatsPull::VERSION");

constexpr size_t MAX_ACCOUNT = 512;
constexpr size_t SECTIONS = 3;  // SUMMARY, OVERVIEW, ACTIVITY
constexpr size_t COPY_CHUNK = 128;
// The probe answer is read through a filter that keeps sync_version only.
constexpr uint8_t PROBE_NESTING = 2;
constexpr size_t PROBE_MAX_BODY = SyncRequest::BUFFER_SIZE - 1;

void putU32(uint8_t* p, const uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t getU32(const uint8_t* p) {
  return uint32_t{p[0]} | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24;
}

// FNV-1a, 32 bit.
struct Fnv {
  uint32_t hash = 2166136261u;
  void bytes(const void* data, const size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; i++) hash = (hash ^ p[i]) * 16777619u;
  }
};

uint32_t fnv(const void* data, const size_t size) {
  Fnv f;
  f.bytes(data, size);
  return f.hash;
}

// HalFile::close() asserts on a file that was never opened.
void closeIfOpen(HalFile& file) {
  if (file) file.close();
}

size_t payloadSize(const uint8_t kind) {
  switch (static_cast<Kind>(kind)) {
    case Kind::SUMMARY:
      return sizeof(Summary);
    case Kind::OVERVIEW:
      return sizeof(Overview);
    case Kind::ACTIVITY:
      return sizeof(Activity);
    case Kind::BOOK_ACTIVITY:
      return sizeof(BookActivity);
    case Kind::STATE:
      return StatsPull::STATE_SIZE;
    case Kind::DEVICE:
      return sizeof(DeviceStats);
    case Kind::DEVICE_BOOKS:
      return sizeof(DeviceBooks);
    case Kind::DEVICE_DAYS:
      return sizeof(DeviceDays);
    case Kind::BOOK_TITLE:
      return sizeof(BookTitle);
  }
  return 0;
}

// Where a kind comes in the file. BOOK_ACTIVITY, DEVICE and BOOK_TITLE repeat, and DEVICE_BOOKS with its DEVICE_DAYS.
int fileRank(const Kind kind) {
  switch (kind) {
    case Kind::SUMMARY:
      return 0;
    case Kind::OVERVIEW:
      return 1;
    case Kind::ACTIVITY:
      return 2;
    case Kind::DEVICE:
      return 3;
    case Kind::DEVICE_BOOKS:
    case Kind::DEVICE_DAYS:
      return 4;
    case Kind::BOOK_ACTIVITY:
      return 5;
    case Kind::BOOK_TITLE:
      return 6;
    case Kind::STATE:
      return 7;
  }
  return -1;
}

uint32_t clockNow() {
  const int64_t now = readingSessionLog::clockNow();
  return now > 0 && now <= INT64_C(0xffffffff) ? static_cast<uint32_t>(now) : 0;
}

// --- Validation of a payload read from the card ---

// The object bytes are checked before any bool field is read: a byte other than 0 or 1 is not a bool.
bool boolByte(const void* object, const size_t offset) { return static_cast<const uint8_t*>(object)[offset] <= 1; }
bool terminated(const char* text, const size_t size) { return std::memchr(text, 0, size) != nullptr; }

bool valid(const statsParsers::Device& d) {
  return terminated(d.id, sizeof(d.id)) && terminated(d.name, sizeof(d.name));
}

bool valid(const Summary& s) {
  if (!boolByte(&s, offsetof(Summary, hasHistory)) || s.deviceCount > statsParsers::MAX_DEVICES) return false;
  for (const auto& d : s.devices) {
    if (!valid(d)) return false;
  }
  return true;
}

bool valid(const Overview& o) {
  return o.historyBytes <= statsParsers::OVERVIEW_HISTORY_BYTES && o.days <= statsParsers::MAX_OVERVIEW_DAYS;
}

bool valid(const ActivityBook& b) { return terminated(b.document, sizeof(b.document)); }

bool valid(const Activity& a) {
  if (a.bookCount > statsParsers::MAX_ACTIVITY_BOOKS) return false;
  for (const auto& b : a.books) {
    if (!valid(b)) return false;
  }
  return true;
}

bool valid(const DeviceStats& d) { return valid(d.device); }

bool valid(const DeviceBooks& d) {
  if (d.deviceId[0] == '\0' || !terminated(d.deviceId, sizeof(d.deviceId)) ||
      !boolByte(&d, offsetof(DeviceBooks, cut)) || d.count > statsParsers::MAX_DEVICE_BOOKS) {
    return false;
  }
  for (size_t i = 0; i < d.count; i++) {
    const statsParsers::DeviceBook& b = d.books[i];
    if (!terminated(b.document, sizeof(b.document)) || !terminated(b.title, sizeof(b.title)) ||
        !terminated(b.author, sizeof(b.author))) {
      return false;
    }
  }
  return true;
}

bool valid(const DeviceDays& d) {
  if (d.deviceId[0] == '\0' || !terminated(d.deviceId, sizeof(d.deviceId)) || d.count > statsParsers::MAX_DEVICE_DAYS ||
      d.newestDay < StatsMath::NO_DAY || d.newestDay > UINT16_MAX) {
    return false;
  }
  for (size_t i = 0; i < d.count; i++) {
    if (d.days[i].book >= statsParsers::MAX_DEVICE_BOOKS || d.days[i].ago >= statsParsers::MAX_DEVICE_BOOK_DAYS) {
      return false;
    }
  }
  return true;
}

bool valid(const BookActivity& b) {
  return valid(b.book) && boolByte(&b, offsetof(BookActivity, completed)) &&
         boolByte(&b, offsetof(BookActivity, startManual)) && boolByte(&b, offsetof(BookActivity, finishManual)) &&
         b.dayCount <= statsParsers::MAX_BOOK_DAYS;
}

bool valid(const BookTitle& b) {
  return b.document[0] != '\0' && terminated(b.document, sizeof(b.document)) && terminated(b.title, sizeof(b.title)) &&
         terminated(b.author, sizeof(b.author));
}

// --- Reading the cache file ---

struct Record {
  uint32_t offset = 0;  // of the record header
  uint32_t at = 0;      // time fetched
  uint32_t check = 0;   // FNV-1a of the payload
};

// Where each record of a valid cache file sits. Checking the payloads reads the whole file.
struct Index {
  HalFile file;
  bool has[SECTIONS] = {};
  Record sections[SECTIONS];
  uint8_t bookCount = 0;
  Record books[StatsPull::MAX_BOOKS];
  uint8_t deviceCount = 0;
  Record devices[StatsPull::MAX_OTHER_DEVICES];
  uint8_t deviceBookCount = 0;
  Record deviceBooks[StatsPull::MAX_OTHER_DEVICES];
  uint8_t titleCount = 0;
  uint32_t titlesAt = 0;  // the first BOOK_TITLE; the others follow it without a gap
  Record state;

  ~Index() { closeIfOpen(file); }

  bool payloadMatches(const Record& r, const size_t size) {
    if (!file.seek(r.offset + StatsPull::RECORD_HEADER_SIZE)) return false;
    Fnv f;
    uint8_t chunk[COPY_CHUNK];
    for (size_t left = size; left > 0;) {
      const size_t n = left < sizeof(chunk) ? left : sizeof(chunk);
      if (file.read(chunk, n) != static_cast<int>(n)) return false;
      f.bytes(chunk, n);
      left -= n;
    }
    return f.hash == r.check;
  }

  // Leaves the file open on success.
  bool open(const std::string& account, const bool checkPayloads) {
    // Storage.replaceFile moves the old file to .bak before the new one takes its place; after a
    // power loss between the two the .bak is the cache.
    const char* source = Storage.exists(StatsPull::PATH)
                             ? StatsPull::PATH
                             : (Storage.exists(StatsPull::BACKUP_PATH) ? StatsPull::BACKUP_PATH : nullptr);
    if (!source || account.size() > MAX_ACCOUNT) return false;
    file = Storage.open(source);
    if (!file) return false;
    if (scan(account, checkPayloads)) return true;
    file.close();
    // The records counted before the damage are not kept either.
    for (bool& section : has) section = false;
    bookCount = deviceCount = deviceBookCount = titleCount = 0;
    return false;
  }

 private:
  bool scan(const std::string& account, const bool checkPayloads) {
    const size_t size = file.size();
    uint8_t header[StatsPull::HEADER_SIZE];
    if (file.read(header, sizeof(header)) != static_cast<int>(sizeof(header)) || header[0] != StatsPull::VERSION) {
      return false;
    }
    const size_t length = header[4] | (static_cast<size_t>(header[5]) << 8);
    char stored[MAX_ACCOUNT];
    if (length != account.size() || file.read(stored, length) != static_cast<int>(length) ||
        account.compare(0, length, stored, length) != 0) {
      return false;
    }
    size_t at = sizeof(header) + length;
    int last = -1;
    bool haveState = false;
    bool daysDue = false;  // the last record was DEVICE_BOOKS: its DEVICE_DAYS comes next
    while (at < size) {
      uint8_t rh[StatsPull::RECORD_HEADER_SIZE];
      if (haveState || !file.seek(at) || file.read(rh, sizeof(rh)) != static_cast<int>(sizeof(rh))) return false;
      const size_t payload = payloadSize(rh[0]);
      if (payload == 0 || size - at - sizeof(rh) < payload) return false;
      const Kind kind = static_cast<Kind>(rh[0]);
      const int rank = fileRank(kind);
      if (rank < last || daysDue != (kind == Kind::DEVICE_DAYS) ||
          (rank == last && kind != Kind::BOOK_ACTIVITY && kind != Kind::DEVICE && kind != Kind::DEVICE_BOOKS &&
           kind != Kind::DEVICE_DAYS && kind != Kind::BOOK_TITLE)) {
        return false;
      }
      daysDue = kind == Kind::DEVICE_BOOKS;
      const Record r{static_cast<uint32_t>(at), getU32(rh + 4), getU32(rh + 8)};
      if (checkPayloads && !payloadMatches(r, payload)) return false;
      if (kind == Kind::STATE) {
        state = r;
        haveState = true;
      } else if (kind == Kind::BOOK_ACTIVITY) {
        if (bookCount == StatsPull::MAX_BOOKS) return false;
        books[bookCount++] = r;
      } else if (kind == Kind::DEVICE) {
        if (deviceCount == StatsPull::MAX_OTHER_DEVICES) return false;
        devices[deviceCount++] = r;
      } else if (kind == Kind::DEVICE_BOOKS) {
        if (deviceBookCount == StatsPull::MAX_OTHER_DEVICES) return false;
        deviceBooks[deviceBookCount++] = r;
      } else if (kind == Kind::BOOK_TITLE) {
        if (titleCount == StatsPull::MAX_BOOK_TITLES) return false;
        if (titleCount++ == 0) titlesAt = r.offset;
      } else if (kind != Kind::DEVICE_DAYS) {  // readDays finds those behind their DEVICE_BOOKS
        has[static_cast<size_t>(kind)] = true;
        sections[static_cast<size_t>(kind)] = r;
      }
      last = rank;
      at += sizeof(rh) + payload;
    }
    return haveState && at == size;
  }

 public:
  // Reads one payload into out and checks it.
  template <typename T>
  bool read(const Record& r, T& out) {
    const bool ok = file.seek(r.offset + StatsPull::RECORD_HEADER_SIZE) &&
                    file.read(&out, sizeof(T)) == static_cast<int>(sizeof(T)) && fnv(&out, sizeof(T)) == r.check &&
                    valid(out);
    if (!ok) std::memset(&out, 0, sizeof(T));
    return ok;
  }

  // The days of deviceBooks[i]: scan() made sure their record comes right after it.
  bool readDays(const uint8_t i, DeviceDays& out) {
    return readAt(deviceBooks[i].offset + StatsPull::RECORD_HEADER_SIZE + sizeof(DeviceBooks), out);
  }

  // The i-th title, 0 .. titleCount - 1.
  Record title(const uint8_t i) const {
    Record r;
    r.offset = titlesAt + i * (StatsPull::RECORD_HEADER_SIZE + sizeof(BookTitle));
    return r;
  }

  // Reads the record at offset, whose place scan() checked but did not keep.
  template <typename T>
  bool readAt(const uint32_t offset, T& out) {
    Record r;
    r.offset = offset;
    uint8_t rh[StatsPull::RECORD_HEADER_SIZE];
    if (!file.seek(r.offset) || file.read(rh, sizeof(rh)) != static_cast<int>(sizeof(rh))) return false;
    r.check = getU32(rh + 8);
    return read(r, out);
  }

  bool readState(uint8_t out[StatsPull::STATE_SIZE]) {
    return file.seek(state.offset + StatsPull::RECORD_HEADER_SIZE) &&
           file.read(out, StatsPull::STATE_SIZE) == static_cast<int>(StatsPull::STATE_SIZE) &&
           fnv(out, StatsPull::STATE_SIZE) == state.check && out[0] <= static_cast<uint8_t>(State::OK);
  }

  // The book record whose document matches; -1 when none does.
  int findBook(const char* document) {
    for (uint8_t i = 0; i < bookCount; i++) {
      char stored[statsParsers::DOCUMENT_SIZE];
      if (file.seek(books[i].offset + StatsPull::RECORD_HEADER_SIZE + offsetof(BookActivity, book) +
                    offsetof(ActivityBook, document)) &&
          file.read(stored, sizeof(stored)) == static_cast<int>(sizeof(stored)) && terminated(stored, sizeof(stored)) &&
          strcasecmp(stored, document) == 0) {
        return i;
      }
    }
    return -1;
  }

  // The device record whose id matches exactly; -1 when none does.
  int findDevice(const char* id) {
    for (uint8_t i = 0; i < deviceCount; i++) {
      char stored[statsParsers::DEVICE_ID_SIZE];
      if (file.seek(devices[i].offset + StatsPull::RECORD_HEADER_SIZE + offsetof(DeviceStats, device) +
                    offsetof(statsParsers::Device, id)) &&
          file.read(stored, sizeof(stored)) == static_cast<int>(sizeof(stored)) && terminated(stored, sizeof(stored)) &&
          strcmp(stored, id) == 0) {
        return i;
      }
    }
    return -1;
  }

  // The device-books record whose device id matches exactly; -1 when none does.
  int findDeviceBooks(const char* id) {
    for (uint8_t i = 0; i < deviceBookCount; i++) {
      char stored[statsParsers::DEVICE_ID_SIZE];
      if (file.seek(deviceBooks[i].offset + StatsPull::RECORD_HEADER_SIZE + offsetof(DeviceBooks, deviceId)) &&
          file.read(stored, sizeof(stored)) == static_cast<int>(sizeof(stored)) && terminated(stored, sizeof(stored)) &&
          strcmp(stored, id) == 0) {
        return i;
      }
    }
    return -1;
  }
};

template <typename T>
bool loadSection(const Kind kind, T& out, uint32_t* fetchedAt) {
  std::memset(&out, 0, sizeof(T));
  if (fetchedAt) *fetchedAt = 0;
  Index index;
  const size_t i = static_cast<size_t>(kind);
  if (!index.open(SyncRequest::account(), false) || !index.has[i] || !index.read(index.sections[i], out)) return false;
  if (fetchedAt) *fetchedAt = index.sections[i].at;
  return true;
}

// --- Writing the cache file ---

// Writes the new file: fetched records, else the old file's, then the STATE record.
class Writer {
 public:
  ~Writer() {
    closeIfOpen(out_);
    if (started_) Storage.remove(StatsPull::TEMP_PATH);
  }

  bool begin(const std::string& account) {
    if (account.size() > MAX_ACCOUNT) return false;
    // A cache of another account, version or a damaged file is not carried over.
    if (old_.open(account, true)) {
      uint8_t state[StatsPull::STATE_SIZE];
      if (old_.readState(state)) {
        syncedAt_ = getU32(state + 8);
        devicesSkipped_ = state[1];
      }
    }
    Storage.mkdir("/.crosspoint");
    out_ = Storage.open(StatsPull::TEMP_PATH, O_WRONLY | O_CREAT | O_TRUNC);
    if (!out_) return false;
    started_ = true;
    uint8_t header[StatsPull::HEADER_SIZE] = {};
    header[0] = StatsPull::VERSION;
    header[4] = static_cast<uint8_t>(account.size() & 0xff);
    header[5] = static_cast<uint8_t>(account.size() >> 8);
    ok_ = write(header, sizeof(header)) && write(account.data(), account.size());
    return ok_;
  }

  bool ok() const { return ok_; }

  void add(const Kind kind, const uint32_t at, const void* payload, const size_t size) {
    uint8_t rh[StatsPull::RECORD_HEADER_SIZE] = {};
    rh[0] = static_cast<uint8_t>(kind);
    putU32(rh + 4, at);
    putU32(rh + 8, fnv(payload, size));
    ok_ = ok_ && write(rh, sizeof(rh)) && write(payload, size);
  }

  // Keeps the old file's section of this kind, when it has one.
  void keep(const Kind kind) {
    const size_t i = static_cast<size_t>(kind);
    if (old_.has[i]) copy(old_.sections[i], payloadSize(static_cast<uint8_t>(kind)));
  }

  // Keeps the old file's activity of this book, when it has it.
  void keepBook(const char* document) {
    if (!old_.file) return;
    const int i = old_.findBook(document);
    if (i >= 0) copy(old_.books[i], sizeof(BookActivity));
  }

  // Keeps every record of the old file, for a refresh that fetched nothing.
  void keepAll() {
    keepSections();
    keepTitles(0);
  }

  // Every record but the titles and the state.
  void keepSections() {
    keep(Kind::SUMMARY);
    keep(Kind::OVERVIEW);
    keep(Kind::ACTIVITY);
    keepDevices();
    keepAllDeviceBooks();
    keepBooks();
  }

  void keepBooks() {
    for (uint8_t i = 0; i < old_.bookCount; i++) copy(old_.books[i], sizeof(BookActivity));
  }

  // Keeps the old file's titles but the first skip ones, the oldest.
  void keepTitles(const size_t skip) {
    for (size_t i = skip; i < old_.titleCount; i++) copy(old_.title(static_cast<uint8_t>(i)), sizeof(BookTitle));
  }

  // The rewrite of a valid old file with these titles added after its own. False when it did not replace the file.
  bool addTitles(const BookTitle* titles, const size_t count, const uint32_t now) {
    if (!old_.file) return false;
    size_t added = 0;
    for (size_t i = 0; i < count; i++) added += titles[i].title[0] != '\0' ? 1 : 0;
    if (added == 0 || added > StatsPull::MAX_BOOK_TITLES) return false;
    keepSections();
    const size_t total = old_.titleCount + added;
    keepTitles(total > StatsPull::MAX_BOOK_TITLES ? total - StatsPull::MAX_BOOK_TITLES : 0);
    for (size_t i = 0; i < count; i++) {
      if (titles[i].title[0] != '\0') add(Kind::BOOK_TITLE, now, &titles[i], sizeof(BookTitle));
    }
    copy(old_.state, StatsPull::STATE_SIZE);
    return replace();
  }

  // Keeps the old file's snapshot of this device, when it has it.
  void keepDevice(const char* id) {
    if (!old_.file) return;
    const int i = old_.findDevice(id);
    if (i >= 0) copy(old_.devices[i], sizeof(DeviceStats));
  }

  void keepDevices() {
    for (uint8_t i = 0; i < old_.deviceCount; i++) copy(old_.devices[i], sizeof(DeviceStats));
  }

  // Keeps the old file's book rows of this device and their days, when it has them.
  void keepDeviceBooks(const char* id) {
    if (!old_.file) return;
    const int i = old_.findDeviceBooks(id);
    if (i >= 0) copyDeviceBooks(static_cast<uint8_t>(i));
  }

  void keepAllDeviceBooks() {
    for (uint8_t i = 0; i < old_.deviceBookCount; i++) copyDeviceBooks(i);
  }

  // Replaces the old file's count, after a successful summary.
  void setDevicesSkipped(const uint8_t skipped) { devicesSkipped_ = skipped; }

  // Writes the STATE record and moves the file into place. cut: the caller ended the refresh before its last GET.
  bool finish(const State state, const uint32_t now, const bool cut = false) {
    if (state == State::OK && !cut) syncedAt_ = now;
    uint8_t payload[StatsPull::STATE_SIZE] = {};
    payload[0] = static_cast<uint8_t>(state);
    payload[1] = devicesSkipped_;
    putU32(payload + 4, now);
    putU32(payload + 8, syncedAt_);
    add(Kind::STATE, now, payload, sizeof(payload));
    return replace();
  }

 private:
  // Closes both files and moves the new one into place.
  bool replace() {
    closeIfOpen(old_.file);
    ok_ = out_.close() && ok_;
    if (!ok_ || !Storage.replaceFile(StatsPull::TEMP_PATH, StatsPull::PATH)) {
      LOG_ERR("RSP", "Could not write the server stats cache");
      return false;
    }
    started_ = false;
    return true;
  }

  bool write(const void* data, const size_t size) { return out_.write(data, size) == size; }

  // The rows record and the days record right after it, in one go.
  void copyDeviceBooks(const uint8_t i) {
    copy(old_.deviceBooks[i], sizeof(DeviceBooks) + StatsPull::RECORD_HEADER_SIZE + sizeof(DeviceDays));
  }

  void copy(const Record& r, const size_t payload) {
    if (!ok_) return;
    uint8_t chunk[COPY_CHUNK];
    ok_ = old_.file.seek(r.offset);
    for (size_t left = StatsPull::RECORD_HEADER_SIZE + payload; ok_ && left > 0;) {
      const size_t n = left < sizeof(chunk) ? left : sizeof(chunk);
      ok_ = old_.file.read(chunk, n) == static_cast<int>(n) && write(chunk, n);
      left -= n;
    }
  }

  Index old_;
  HalFile out_;
  uint32_t syncedAt_ = 0;
  uint8_t devicesSkipped_ = 0;
  bool started_ = false;
  bool ok_ = false;
};

// --- The refresh ---

// The doc id of the last valid line of the session log. Reads only the end of the log unless
// the last lines are all invalid.
bool newestDocument(char out[SessionLogReader::DOC_ID_LENGTH + 1]) {
  out[0] = '\0';
  SessionLogReader reader;
  if (!reader.open(0)) return false;
  const size_t size = reader.logSize();
  SessionLogReader::Session session;
  for (size_t window = 2 * SessionLogReader::MAX_LINE;; window *= 8) {
    const size_t start = size > window ? size - window : 0;
    // A start inside a line skips that partial line as invalid.
    if (!reader.open(start)) return false;
    bool found = false;
    while (reader.next(session)) {
      std::memcpy(out, session.doc, sizeof(session.doc));
      found = true;
    }
    if (found) return true;
    if (start == 0) return false;
  }
}

struct Books {
  struct Entry {
    char doc[SessionLogReader::DOC_ID_LENGTH + 1];
    int32_t lastDay;
    uint32_t order;  // file order: a later book wins a tie
  };
  Entry entries[StatsPull::MAX_BOOKS];
  size_t count = 0;
  uint32_t seen = 0;

  static bool newer(const Entry& a, const Entry& b) {
    return a.lastDay != b.lastDay ? a.lastDay > b.lastDay : a.order > b.order;
  }

  static bool visit(const StatsCache::Book& book, void* context) {
    auto& self = *static_cast<Books*>(context);
    Entry entry{};
    std::memcpy(entry.doc, book.doc, sizeof(entry.doc));
    entry.lastDay = book.lastDay;
    entry.order = self.seen++;
    size_t slot = self.count;
    if (self.count == StatsPull::MAX_BOOKS) {
      slot = 0;
      for (size_t i = 1; i < self.count; i++) {
        if (newer(self.entries[slot], self.entries[i])) slot = i;
      }
      if (!newer(entry, self.entries[slot])) return true;
    } else {
      self.count++;
    }
    self.entries[slot] = entry;
    return true;
  }

  // The most recently read local books, newest first. False when the local cache cannot be read.
  bool select() {
    if (!StatsCache::forEachBook(visit, this)) {
      count = 0;
      return false;
    }
    for (size_t i = 1; i < count; i++) {
      for (size_t j = i; j > 0 && newer(entries[j], entries[j - 1]); j--) {
        const Entry swap = entries[j];
        entries[j] = entries[j - 1];
        entries[j - 1] = swap;
      }
    }
    return true;
  }
};

// The other devices of a successful summary, in its order: never this device or the shared
// session id, no repeats.
struct DeviceIds {
  char ids[StatsPull::MAX_OTHER_DEVICES][statsParsers::DEVICE_ID_SIZE];
  size_t count = 0;
  uint8_t skipped = 0;
  bool listed = false;  // false: the summary GET failed, so the cached devices stay

  void collect(const Summary& summary, const std::string& self) {
    count = 0;
    listed = true;
    uint32_t notFetched = summary.devicesTotal > summary.deviceCount ? summary.devicesTotal - summary.deviceCount : 0;
    for (uint8_t i = 0; i < summary.deviceCount; i++) {
      const char* id = summary.devices[i].id;
      if (id[0] == '\0') {
        notFetched++;
        continue;
      }
      // The shared session id holds no device's own figures; StatsSource never counts it.
      if (strcasecmp(id, self.c_str()) == 0 || strcasecmp(id, KOReaderSyncClient::DEVICE_ID) == 0 || has(id)) {
        continue;
      }
      if (count == StatsPull::MAX_OTHER_DEVICES) {
        notFetched++;
        continue;
      }
      std::memcpy(ids[count++], id, sizeof(ids[0]));
    }
    skipped = notFetched > UINT8_MAX ? UINT8_MAX : static_cast<uint8_t>(notFetched);
  }

 private:
  bool has(const char* id) const {
    for (size_t i = 0; i < count; i++) {
      if (strcmp(ids[i], id) == 0) return true;
    }
    return false;
  }
};

// Why the probe did not offer the extensions: the probe answers only true or false.
State probeFailure(SyncRequest& sync, const char* document) {
  JsonDocument filter;
  filter["sync_version"] = true;
  JsonDocument doc;
  const int status = sync.exchange(SyncRequest::Method::GET,
                                   KOREADER_STORE.getBaseUrl() + "/api/v1/bookmarks/" + document + "?cursor=0&limit=1",
                                   0, doc, filter, PROBE_NESTING, PROBE_MAX_BODY);
  if (status == 401) return State::SIGN_IN_FAILED;
  if (status == 404 || (status == 200 && doc["sync_version"].as<unsigned>() != 2)) return State::UNSUPPORTED;
  return State::FAILED;
}

// Asks the server whether it offers the stats: OK, UNSUPPORTED, SIGN_IN_FAILED or FAILED.
State askOffer(SyncRequest& sync, const char* document) {
  if (StatsSyncClient::offered(sync, document)) return State::OK;
  const State failure = probeFailure(sync, document);
  LOG_INF("RSP", "Extensions not offered: state=%d", static_cast<int>(failure));
  return failure;
}

// Failed GETs in a row after which the rest are not sent: each may have waited out the HTTP
// client's timeout, with the screen blocked. One failure alone continues, so an /stats/activity
// answer too big to parse does not stop the per-book GETs.
constexpr uint8_t MAX_FAILURES_IN_ROW = 2;

struct Tally {
  bool signInFailed = false;
  bool anyOk = false;
  uint8_t unsupported = 0;  // account GETs that answered 404
  uint8_t failuresInRow = 0;

  void count(const Outcome outcome) {
    signInFailed = signInFailed || outcome == Outcome::SIGN_IN_FAILED;
    anyOk = anyOk || outcome == Outcome::OK;
    if (outcome == Outcome::UNSUPPORTED) unsupported++;
    failuresInRow = outcome == Outcome::TRANSIENT ? failuresInRow + 1 : 0;
  }
  bool stop() const { return signInFailed || failuresInRow >= MAX_FAILURES_IN_ROW; }
  State state() const {
    if (signInFailed) return State::SIGN_IN_FAILED;
    if (anyOk) return State::OK;
    return unsupported == SECTIONS ? State::UNSUPPORTED : State::FAILED;
  }
};

// One account GET into a block allocated for it; the old section stays when it fails.
template <typename T, typename Fetch>
Outcome fetchSection(Writer& writer, const Kind kind, const uint32_t now, Fetch fetch) {
  auto data = makeUniqueNoThrow<T>();
  const Outcome outcome = data ? fetch(*data) : Outcome::TRANSIENT;
  if (!data) LOG_ERR("RSP", "No memory for server stats section %d", static_cast<int>(kind));
  if (outcome == Outcome::OK) {
    writer.add(kind, now, data.get(), sizeof(T));
  } else {
    writer.keep(kind);
  }
  LOG_INF("RSP", "Server stats section %d: outcome=%d", static_cast<int>(kind), static_cast<int>(outcome));
  return outcome;
}

// The snapshot of each other device the summary listed. since bounds the days the server sends
// to about DEVICE_DAYS, so the body stays under its cap.
void fetchDevices(StatsSyncClient& client, Writer& writer, const uint32_t now, const DeviceIds* devices, Tally& tally) {
  constexpr uint32_t WINDOW = (statsParsers::DEVICE_DAYS + 1) * 86400u;
  // Without a clock there is no since, and a whole history would not fit the body cap.
  if (!devices || !devices->listed || now <= WINDOW) {
    writer.keepDevices();
    return;
  }
  writer.setDevicesSkipped(devices->skipped);
  if (devices->skipped > 0) LOG_INF("RSP", "Server stats: %u other devices skipped", devices->skipped);
  const uint32_t since = now - WINDOW;
  auto data = makeUniqueNoThrow<DeviceStats>();
  if (!data) LOG_ERR("RSP", "No memory for device server stats");
  for (size_t i = 0; i < devices->count; i++) {
    const char* id = devices->ids[i];
    if (!data || tally.stop() || !writer.ok()) {
      writer.keepDevice(id);
      continue;
    }
    const Outcome outcome = statsParsers::fetchDeviceStats(client, id, since, *data);
    if (outcome == Outcome::OK) {
      writer.add(Kind::DEVICE, now, data.get(), sizeof(DeviceStats));
    } else if (outcome != Outcome::NOT_FOUND) {
      writer.keepDevice(id);
    }
    tally.count(outcome);
  }
}

// One device's book rows being fetched, with the two page cursors: one heap block for the step
// (about 6 KB) instead of 258 bytes more on the task stack.
struct BookRows {
  DeviceBooks rows;
  char cursor[statsParsers::CURSOR_SIZE];  // sent with the page being fetched
  char next[statsParsers::CURSOR_SIZE];    // the answer's cursor for the page after
};

// The book rows of each other device the summary listed, in the same order. Needs no clock. A
// device's rows and their days are replaced only when every page of them was fetched: else the old
// ones stay.
void fetchDeviceBooks(StatsSyncClient& client, Writer& writer, const uint32_t now, const DeviceIds* devices,
                      Tally& tally) {
  if (!devices || !devices->listed) {
    writer.keepAllDeviceBooks();
    return;
  }
  auto data = makeUniqueNoThrow<BookRows>();
  auto days = makeUniqueNoThrow<DeviceDays>();
  if (!data || !days) LOG_ERR("RSP", "No memory for device book rows");
  const int32_t today = StatsMath::today(now);
  for (size_t i = 0; i < devices->count; i++) {
    const char* id = devices->ids[i];
    if (!data || !days || tally.stop() || !writer.ok()) {
      writer.keepDeviceBooks(id);
      continue;
    }
    std::memset(&data->rows, 0, sizeof(data->rows));
    std::memcpy(data->rows.deviceId, id, sizeof(data->rows.deviceId));
    statsParsers::clearDeviceDays(*days, id);
    data->cursor[0] = '\0';
    data->next[0] = '\0';
    Outcome outcome = Outcome::OK;
    bool done = false;
    size_t pages = 0;
    while (!done) {
      outcome = statsParsers::fetchDeviceBooks(client, data->cursor, data->rows, data->next, days.get(), today);
      tally.count(outcome);
      pages++;
      if (outcome != Outcome::OK) break;
      if (data->next[0] == '\0' || data->rows.cut) {
        done = true;
      } else if (pages == StatsPull::MAX_DEVICE_BOOK_PAGES) {
        data->rows.cut = true;
        done = true;
      } else if (tally.stop()) {
        break;
      } else {
        std::memcpy(data->cursor, data->next, sizeof(data->cursor));
      }
    }
    if (done) {
      writer.add(Kind::DEVICE_BOOKS, now, &data->rows, sizeof(DeviceBooks));
      writer.add(Kind::DEVICE_DAYS, now, days.get(), sizeof(DeviceDays));
    } else if (!(outcome == Outcome::NOT_FOUND && pages == 1)) {
      writer.keepDeviceBooks(id);
    }
    LOG_INF("RSP", "Device book rows: outcome=%d pages=%u rows=%u", static_cast<int>(outcome),
            static_cast<unsigned>(pages), done ? data->rows.count : 0u);
  }
}

// The per-book GETs, newest local book first.
void fetchBooks(StatsSyncClient& client, Writer& writer, const uint32_t now, const int16_t offset, Tally& tally) {
  const auto books = makeUniqueNoThrow<Books>();
  auto data = makeUniqueNoThrow<BookActivity>();
  if (!books || !data || !books->select()) {
    LOG_ERR("RSP", "Per-book server stats skipped: no memory or no local stats cache");
    writer.keepBooks();
    return;
  }
  for (size_t i = 0; i < books->count; i++) {
    const char* doc = books->entries[i].doc;
    if (tally.stop() || !writer.ok()) {
      writer.keepBook(doc);
      continue;
    }
    const Outcome outcome = statsParsers::fetchBookActivity(client, doc, offset, *data);
    if (outcome == Outcome::OK) {
      writer.add(Kind::BOOK_ACTIVITY, now, data.get(), sizeof(BookActivity));
    } else if (outcome != Outcome::NOT_FOUND) {
      writer.keepBook(doc);
    }
    tally.count(outcome);
  }
}

State fetchAll(StatsSyncClient& client, Writer& writer, const uint32_t now) {
  const int16_t offset = StatsMath::utcOffsetMinutesAt(now);
  Tally tally;
  const auto stop = [&] { return tally.stop() || !writer.ok(); };
  const auto devices = makeUniqueNoThrow<DeviceIds>();
  if (!devices) LOG_ERR("RSP", "No memory for the device list: cached devices kept");
  const std::string self = statsDeviceId::get();
  tally.count(fetchSection<Summary>(writer, Kind::SUMMARY, now, [&](Summary& out) {
    const Outcome outcome = statsParsers::fetchSummary(client, out);
    if (outcome == Outcome::OK && devices) devices->collect(out, self);
    return outcome;
  }));
  if (stop()) {
    writer.keep(Kind::OVERVIEW);
  } else {
    tally.count(fetchSection<Overview>(writer, Kind::OVERVIEW, now, [&](Overview& out) {
      return statsParsers::fetchOverview(client, offset, StatsPull::OVERVIEW_DAYS, out);
    }));
  }
  if (stop()) {
    writer.keep(Kind::ACTIVITY);
  } else {
    tally.count(fetchSection<Activity>(
        writer, Kind::ACTIVITY, now, [&](Activity& out) { return statsParsers::fetchActivity(client, offset, out); }));
  }
  fetchDevices(client, writer, now, devices.get(), tally);
  fetchDeviceBooks(client, writer, now, devices.get(), tally);
  // Last: these GETs only feed the Book Stats chart, so their failures cannot stop the others.
  fetchBooks(client, writer, now, offset, tally);
  writer.keepTitles(0);
  return tally.state();
}

// Records a refresh that stopped before the GETs, keeping every cached section.
State recordStopped(Writer& writer, const State state) {
  writer.keepAll();
  return writer.finish(state, clockNow()) ? state : State::FAILED;
}

State gate(char doc[SessionLogReader::DOC_ID_LENGTH + 1]) {
  if (!KOREADER_STORE.hasCredentials()) return State::NOT_SET_UP;
  if (KOREADER_STORE.getServerType() == KOReaderServerType::KOSYNC) return State::UNSUPPORTED;
  return newestDocument(doc) ? State::OK : State::NO_SESSIONS;
}
}  // namespace

StatsPull::State StatsPull::precheck() {
  char doc[SessionLogReader::DOC_ID_LENGTH + 1];
  return gate(doc);
}

StatsPull::State StatsPull::state() {
  if (!KOREADER_STORE.hasCredentials()) return State::NOT_SET_UP;
  if (KOREADER_STORE.getServerType() == KOReaderServerType::KOSYNC) return State::UNSUPPORTED;
  Info info;
  if (loadInfo(info)) return info.state;
  return precheck() == State::NO_SESSIONS ? State::NO_SESSIONS : State::NEVER_SYNCED;
}

namespace {
// The gate and the heap check every run starts with. OK: doc names the book to probe with.
State start(const SyncRequest& sync, char doc[SessionLogReader::DOC_ID_LENGTH + 1]) {
  const State gated = gate(doc);
  if (gated != State::OK) return gated;
  if (sync.ready()) return State::OK;
  LOG_ERR("RSP", "Refresh skipped: insufficient heap");
  return State::FAILED;
}

State run(SyncRequest& sync, const bool upload, const StatsSyncClient::Mode mode, State offer,
          const StatsPull::CutFn cut) {
  char doc[SessionLogReader::DOC_ID_LENGTH + 1];
  const State started = start(sync, doc);
  if (started != State::OK) return started;

  const auto writer = makeUniqueNoThrow<Writer>();
  if (!writer) return State::FAILED;
  const bool writable = writer->begin(SyncRequest::account());
  if (!writable) LOG_ERR("RSP", "Server stats cache not writable");
  const auto cutShort = [cut](const State state) { return state == State::FAILED && cut && cut(); };

  if (offer == State::NEVER_SYNCED || offer == State::FAILED) offer = askOffer(sync, doc);
  if (offer != State::OK) return writable && !cutShort(offer) ? recordStopped(*writer, offer) : offer;

  StatsSyncClient client(sync, true, mode);
  if (upload) {
    // Sessions first, so the server figures below count the newest ones.
    if (!readingSessionLog::upload(sync)) LOG_ERR("RSP", "Reading session upload failed");
    const Outcome uploaded = StatsUploader::upload(sync, client);
    LOG_INF("RSP", "Stats upload: outcome=%d", static_cast<int>(uploaded));
    if (uploaded == Outcome::SIGN_IN_FAILED) {
      return writable ? recordStopped(*writer, State::SIGN_IN_FAILED) : State::SIGN_IN_FAILED;
    }
  }
  if (!writable) return State::FAILED;

  const uint32_t now = clockNow();
  const State fetched = fetchAll(client, *writer, now);
  if (cutShort(fetched)) return fetched;
  // A failed write keeps the old file.
  return writer->ok() && writer->finish(fetched, now, cut && cut()) ? fetched : State::FAILED;
}
}  // namespace

StatsPull::State StatsPull::refresh(SyncRequest& sync) {
  return run(sync, true, StatsSyncClient::Mode::REFRESH, State::NEVER_SYNCED, nullptr);
}

StatsPull::State StatsPull::probe(SyncRequest& sync) {
  char doc[SessionLogReader::DOC_ID_LENGTH + 1];
  const State started = start(sync, doc);
  return started == State::OK ? askOffer(sync, doc) : started;
}

StatsPull::State StatsPull::download(SyncRequest& sync, const StatsSyncClient::Mode mode, const State offer,
                                     const CutFn cut) {
  return run(sync, false, mode, offer, cut);
}

bool StatsPull::loadInfo(Info& out) {
  out = Info{};
  Index index;
  uint8_t state[STATE_SIZE];
  if (!index.open(SyncRequest::account(), false) || !index.readState(state)) return false;
  out.state = static_cast<State>(state[0]);
  out.refreshedAt = getU32(state + 4);
  out.syncedAt = getU32(state + 8);
  out.hasSummary = index.has[static_cast<size_t>(Kind::SUMMARY)];
  out.hasOverview = index.has[static_cast<size_t>(Kind::OVERVIEW)];
  out.hasActivity = index.has[static_cast<size_t>(Kind::ACTIVITY)];
  out.summaryAt = out.hasSummary ? index.sections[static_cast<size_t>(Kind::SUMMARY)].at : 0;
  out.overviewAt = out.hasOverview ? index.sections[static_cast<size_t>(Kind::OVERVIEW)].at : 0;
  out.activityAt = out.hasActivity ? index.sections[static_cast<size_t>(Kind::ACTIVITY)].at : 0;
  out.bookCount = index.bookCount;
  out.deviceCount = index.deviceCount;
  out.deviceBookCount = index.deviceBookCount;
  out.devicesSkipped = state[1];
  return true;
}

bool StatsPull::loadSummary(Summary& out, uint32_t* fetchedAt) { return loadSection(Kind::SUMMARY, out, fetchedAt); }

bool StatsPull::loadOverview(Overview& out, uint32_t* fetchedAt) { return loadSection(Kind::OVERVIEW, out, fetchedAt); }

bool StatsPull::loadActivity(Activity& out, uint32_t* fetchedAt) { return loadSection(Kind::ACTIVITY, out, fetchedAt); }

bool StatsPull::readBookActivity(const size_t index, BookActivity& out, uint32_t* fetchedAt) {
  std::memset(&out, 0, sizeof(out));
  if (fetchedAt) *fetchedAt = 0;
  Index file;
  if (!file.open(SyncRequest::account(), false) || index >= file.bookCount || !file.read(file.books[index], out)) {
    return false;
  }
  if (fetchedAt) *fetchedAt = file.books[index].at;
  return true;
}

bool StatsPull::findBookActivity(const char* document, BookActivity& out, uint32_t* fetchedAt) {
  std::memset(&out, 0, sizeof(out));
  if (fetchedAt) *fetchedAt = 0;
  Index file;
  if (!document || !file.open(SyncRequest::account(), false)) return false;
  const int i = file.findBook(document);
  if (i < 0 || !file.read(file.books[i], out)) return false;
  if (fetchedAt) *fetchedAt = file.books[i].at;
  return true;
}

bool StatsPull::readDeviceStats(const size_t index, DeviceStats& out, uint32_t* fetchedAt) {
  std::memset(&out, 0, sizeof(out));
  if (fetchedAt) *fetchedAt = 0;
  Index file;
  if (!file.open(SyncRequest::account(), false) || index >= file.deviceCount || !file.read(file.devices[index], out)) {
    return false;
  }
  if (fetchedAt) *fetchedAt = file.devices[index].at;
  return true;
}

bool StatsPull::readDeviceBooks(const size_t index, DeviceBooks& out, uint32_t* fetchedAt) {
  std::memset(&out, 0, sizeof(out));
  if (fetchedAt) *fetchedAt = 0;
  Index file;
  if (!file.open(SyncRequest::account(), false) || index >= file.deviceBookCount ||
      !file.read(file.deviceBooks[index], out)) {
    return false;
  }
  if (fetchedAt) *fetchedAt = file.deviceBooks[index].at;
  return true;
}

bool StatsPull::readDeviceDays(const size_t index, DeviceDays& out) {
  std::memset(&out, 0, sizeof(out));
  Index file;
  return file.open(SyncRequest::account(), false) && index < file.deviceBookCount &&
         file.readDays(static_cast<uint8_t>(index), out);
}

void StatsPull::forEachBookTitle(const BookTitleVisitor visit, void* context) {
  Index file;
  if (!file.open(SyncRequest::account(), false)) return;
  BookTitle title;
  for (uint8_t i = 0; i < file.titleCount; i++) {
    if (file.readAt(file.title(i).offset, title)) visit(title, context);
  }
}

bool StatsPull::saveBookTitles(const BookTitle* titles, const size_t count) {
  const auto writer = makeUniqueNoThrow<Writer>();
  return writer && writer->begin(SyncRequest::account()) && writer->addTitles(titles, count, clockNow());
}

#endif
