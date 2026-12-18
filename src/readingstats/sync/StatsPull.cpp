#if CROSSMX_READING_STATS

#include "StatsPull.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <Memory.h>
#include <strings.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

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
static_assert(sizeof(Summary) == 748, "Summary layout changed: bump StatsPull::VERSION");
static_assert(sizeof(Overview) == 100, "Overview layout changed: bump StatsPull::VERSION");
static_assert(sizeof(Activity) == 3084, "Activity layout changed: bump StatsPull::VERSION");
static_assert(sizeof(BookActivity) == 1388, "BookActivity layout changed: bump StatsPull::VERSION");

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
  }
  return 0;
}

uint32_t clockNow() {
  const int64_t now = readingSessionLog::clockNow();
  return now > 0 && now <= INT64_C(0xffffffff) ? static_cast<uint32_t>(now) : 0;
}

// --- Validation of a payload read from the card ---

// The object bytes are checked before any bool field is read: a byte other than 0 or 1 is not a bool.
bool boolByte(const void* object, const size_t offset) { return static_cast<const uint8_t*>(object)[offset] <= 1; }
bool terminated(const char* text, const size_t size) { return std::memchr(text, 0, size) != nullptr; }

bool valid(const Summary& s) {
  if (!boolByte(&s, offsetof(Summary, hasHistory)) || s.deviceCount > statsParsers::MAX_DEVICES) return false;
  for (const auto& d : s.devices) {
    if (!terminated(d.id, sizeof(d.id)) || !terminated(d.name, sizeof(d.name))) return false;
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

bool valid(const BookActivity& b) {
  return valid(b.book) && boolByte(&b, offsetof(BookActivity, completed)) &&
         boolByte(&b, offsetof(BookActivity, startManual)) && boolByte(&b, offsetof(BookActivity, finishManual)) &&
         b.dayCount <= statsParsers::MAX_BOOK_DAYS;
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
    while (at < size) {
      uint8_t rh[StatsPull::RECORD_HEADER_SIZE];
      if (haveState || !file.seek(at) || file.read(rh, sizeof(rh)) != static_cast<int>(sizeof(rh))) return false;
      const size_t payload = payloadSize(rh[0]);
      // Kinds come in order; only BOOK_ACTIVITY repeats.
      if (payload == 0 || size - at - sizeof(rh) < payload || static_cast<int>(rh[0]) < last ||
          (static_cast<int>(rh[0]) == last && static_cast<Kind>(rh[0]) != Kind::BOOK_ACTIVITY)) {
        return false;
      }
      const Record r{static_cast<uint32_t>(at), getU32(rh + 4), getU32(rh + 8)};
      if (checkPayloads && !payloadMatches(r, payload)) return false;
      const Kind kind = static_cast<Kind>(rh[0]);
      if (kind == Kind::STATE) {
        state = r;
        haveState = true;
      } else if (kind == Kind::BOOK_ACTIVITY) {
        if (bookCount == StatsPull::MAX_BOOKS) return false;
        books[bookCount++] = r;
      } else {
        has[static_cast<size_t>(kind)] = true;
        sections[static_cast<size_t>(kind)] = r;
      }
      last = rh[0];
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
      if (old_.readState(state)) syncedAt_ = getU32(state + 8);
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
    keep(Kind::SUMMARY);
    keep(Kind::OVERVIEW);
    keep(Kind::ACTIVITY);
    keepBooks();
  }

  void keepBooks() {
    for (uint8_t i = 0; i < old_.bookCount; i++) copy(old_.books[i], sizeof(BookActivity));
  }

  // Writes the STATE record and moves the file into place.
  bool finish(const State state, const uint32_t now) {
    if (state == State::OK) syncedAt_ = now;
    uint8_t payload[StatsPull::STATE_SIZE] = {};
    payload[0] = static_cast<uint8_t>(state);
    putU32(payload + 4, now);
    putU32(payload + 8, syncedAt_);
    add(Kind::STATE, now, payload, sizeof(payload));
    closeIfOpen(old_.file);
    ok_ = out_.close() && ok_;
    if (!ok_ || !Storage.replaceFile(StatsPull::TEMP_PATH, StatsPull::PATH)) {
      LOG_ERR("RSP", "Could not write the server stats cache");
      return false;
    }
    started_ = false;
    return true;
  }

 private:
  bool write(const void* data, const size_t size) { return out_.write(data, size) == size; }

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

State fetchAll(StatsSyncClient& client, Writer& writer, const uint32_t now) {
  const int16_t offset = StatsMath::utcOffsetMinutesAt(now);
  Tally tally;
  const auto stop = [&] { return tally.stop() || !writer.ok(); };
  tally.count(fetchSection<Summary>(writer, Kind::SUMMARY, now,
                                    [&](Summary& out) { return statsParsers::fetchSummary(client, out); }));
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

  const auto books = makeUniqueNoThrow<Books>();
  auto data = makeUniqueNoThrow<BookActivity>();
  if (!books || !data || !books->select()) {
    LOG_ERR("RSP", "Per-book server stats skipped: no memory or no local stats cache");
    writer.keepBooks();
    return tally.state();
  }
  for (size_t i = 0; i < books->count; i++) {
    const char* doc = books->entries[i].doc;
    if (stop()) {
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

StatsPull::State StatsPull::refresh(SyncRequest& sync) {
  char doc[SessionLogReader::DOC_ID_LENGTH + 1];
  const State gated = gate(doc);
  if (gated != State::OK) return gated;
  if (!sync.ready()) {
    LOG_ERR("RSP", "Refresh skipped: insufficient heap");
    return State::FAILED;
  }

  const auto writer = makeUniqueNoThrow<Writer>();
  if (!writer) return State::FAILED;
  const bool writable = writer->begin(SyncRequest::account());
  if (!writable) LOG_ERR("RSP", "Server stats cache not writable");

  if (!StatsSyncClient::offered(sync, doc)) {
    const State failure = probeFailure(sync, doc);
    LOG_INF("RSP", "Extensions not offered: state=%d", static_cast<int>(failure));
    return writable ? recordStopped(*writer, failure) : failure;
  }
  // Sessions first, so the server figures below count the newest ones.
  if (!readingSessionLog::upload(sync)) LOG_ERR("RSP", "Reading session upload failed");
  StatsSyncClient client(sync, true, StatsSyncClient::Mode::REFRESH);
  const Outcome uploaded = StatsUploader::upload(sync, client);
  LOG_INF("RSP", "Stats upload: outcome=%d", static_cast<int>(uploaded));
  if (uploaded == Outcome::SIGN_IN_FAILED) {
    return writable ? recordStopped(*writer, State::SIGN_IN_FAILED) : State::SIGN_IN_FAILED;
  }
  if (!writable) return State::FAILED;

  const uint32_t now = clockNow();
  const State fetched = fetchAll(client, *writer, now);
  // A failed write keeps the old file.
  return writer->ok() && writer->finish(fetched, now) ? fetched : State::FAILED;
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

#endif
