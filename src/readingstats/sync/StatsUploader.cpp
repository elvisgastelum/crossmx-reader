#if CROSSMX_READING_STATS

#include "StatsUploader.h"

#include <Logging.h>
#include <Memory.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "StatsDeviceId.h"
#include "UploadState.h"
#include "readingstats/SessionLogReader.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMath.h"
#include "readingstats/time/TimeState.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncRequest.h"

namespace {
using Outcome = StatsSyncClient::Outcome;
using Endpoint = StatsSyncClient::Endpoint;

// Part of every fingerprint: bump it when the payload changes, so every snapshot goes out again.
constexpr uint32_t PAYLOAD_REVISION = 1;
constexpr int64_t EPOCH_2000 = 946684800;
constexpr int64_t DAY_SECONDS = 86400;

// FNV-1a, 32 bit. 0 is kept for "never sent".
struct Fingerprint {
  uint32_t hash = 2166136261u;
  void bytes(const void* data, const size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; i++) hash = (hash ^ p[i]) * 16777619u;
  }
  void u32(const uint32_t v) {
    const uint8_t b[4] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
                          static_cast<uint8_t>(v >> 24)};
    bytes(b, sizeof(b));
  }
  void u64(const uint64_t v) {
    u32(static_cast<uint32_t>(v));
    u32(static_cast<uint32_t>(v >> 32));
  }
  uint32_t value() const { return hash == UploadState::NOT_SENT ? 1 : hash; }
};

// The anchor and bitmap are left out: they move with today without new reading.
uint32_t globalFingerprint(const StatsMath::Snapshot& s) {
  Fingerprint f;
  f.u32(PAYLOAD_REVISION);
  f.u32(s.sessions);
  f.u64(s.seconds);
  f.u32(s.pages);
  f.u32(s.completed);
  for (const uint32_t v : s.tod) f.u32(v);
  for (const uint32_t v : s.dow) f.u32(v);
  f.u32(s.streak);
  return f.value();
}

uint32_t bookFingerprint(const StatsCache::Book& b) {
  Fingerprint f;
  f.u32(PAYLOAD_REVISION);
  f.bytes(b.doc, std::strlen(b.doc));
  f.bytes(b.title, std::strlen(b.title) + 1);
  f.u32(static_cast<uint32_t>(b.firstDay));
  f.u32(static_cast<uint32_t>(b.lastDay));
  f.u32(static_cast<uint32_t>(b.finishDay));
  f.u32(b.sessions);
  f.u32(b.seconds);
  f.u32(b.pages);
  f.u32(b.pagedSeconds);
  for (const uint32_t v : b.tod) f.u32(v);
  f.u32(b.lastToBp);
  f.u32(b.finished ? 1 : 0);
  return f.value();
}

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseDoc(const char* hex, uint8_t out[UploadState::DOC_BYTES]) {
  if (std::strlen(hex) != 2 * UploadState::DOC_BYTES) return false;
  for (size_t i = 0; i < UploadState::DOC_BYTES; i++) {
    const int hi = hexValue(hex[2 * i]);
    const int lo = hexValue(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = static_cast<uint8_t>(hi << 4 | lo);
  }
  return true;
}

uint32_t addSaturated(const uint32_t a, const uint32_t b) { return b > UINT32_MAX - a ? UINT32_MAX : a + b; }

// Midnight UTC of a local day, as docs/guides/crossink-stats-sync.md asks for dates; 0 when none.
uint64_t dayStart(const int32_t day) {
  return day == StatsMath::NO_DAY ? 0 : static_cast<uint64_t>(EPOCH_2000 + int64_t{day} * DAY_SECONDS);
}

// Appends to a fixed buffer; after the first overflow every call is a no-op and ok stays false.
struct Writer {
  char* buf;
  size_t cap;  // len stays below cap, so a NUL always fits
  size_t len = 0;
  bool ok = true;

  void add(const char* format, ...) {
    if (!ok) return;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(buf + len, cap - len, format, args);
    va_end(args);
    if (n < 0 || static_cast<size_t>(n) >= cap - len) {
      ok = false;
      return;
    }
    len += static_cast<size_t>(n);
  }

  // A JSON string. Titles are UTF-8; only quotes, backslashes and control bytes need escapes.
  void addString(const char* text) {
    add("\"");
    for (const char* p = text; ok && *p; p++) {
      const auto c = static_cast<unsigned char>(*p);
      if (c == '"' || c == '\\') {
        add("\\%c", c);
      } else if (c < 0x20) {
        add("\\u%04x", c);
      } else {
        add("%c", c);
      }
    }
    add("\"");
  }

  void addCounts(const char* name, const uint32_t* values, const size_t count) {
    add("\"%s\":[", name);
    for (size_t i = 0; i < count; i++) add(i ? ",%lu" : "%lu", static_cast<unsigned long>(values[i]));
    add("]");
  }
};

struct Context {
  UploadState state;
  std::string account;
  std::string deviceId;
  char counterId[UploadState::COUNTER_ID_HEX + 1] = {};
  bool haveId = false;
};

// The counter id is stored before it is first sent, so an acknowledged upload never carries an id
// the device forgets.
bool ensureCounterId(Context& ctx) {
  if (!ctx.haveId) {
    if (!ctx.state.create(ctx.account)) return false;
    ctx.haveId = true;
  }
  ctx.state.counterIdHex(ctx.counterId);
  return true;
}

struct GlobalWork {
  StatsCache::Summary summary;
  StatsMath::Snapshot snapshot;
};

size_t writeGlobal(char* body, const StatsMath::Snapshot& s, const Context& ctx) {
  Writer w{body, SyncRequest::BUFFER_SIZE};
  w.add("{\"counter_id\":\"%s\",\"device_id\":", ctx.counterId);
  w.addString(ctx.deviceId.c_str());
  w.add(",\"device\":\"%s\",\"v\":%u,\"sessions\":%lu,\"seconds\":%llu,\"pages\":%lu,\"completed\":%lu,",
        StatsUploader::DEVICE_NAME, static_cast<unsigned>(StatsUploader::SNAPSHOT_V),
        static_cast<unsigned long>(s.sessions), static_cast<unsigned long long>(s.seconds),
        static_cast<unsigned long>(s.pages), static_cast<unsigned long>(s.completed));
  w.addCounts("tod", s.tod, StatsMath::TIME_OF_DAY_COUNT);
  w.add(",");
  w.addCounts("dow", s.dow, 7);
  // Without any dated session the bitmap is empty, and the server needs a day count >= 0.
  const long anchor = s.anchorDay == StatsMath::NO_DAY ? 0 : static_cast<long>(s.anchorDay);
  w.add(",\"anchor_day\":%ld,\"history_b64\":\"%s\",\"streak\":%lu}", anchor, s.historyB64,
        static_cast<unsigned long>(s.streak));
  return w.ok ? w.len : 0;
}

Outcome uploadGlobal(SyncRequest& sync, StatsSyncClient& client, Context& ctx, const int32_t today) {
  auto work = makeUniqueNoThrow<GlobalWork>();
  if (!work) {
    LOG_ERR("RSU", "No memory for the global snapshot");
    return Outcome::TRANSIENT;
  }
  if (!StatsCache::load(work->summary)) {
    LOG_ERR("RSU", "Stats cache unreadable");
    return Outcome::TRANSIENT;
  }
  if (work->summary.sessions == 0) return Outcome::OK;
  work->summary.snapshot(today, work->snapshot);
  const uint32_t fingerprint = globalFingerprint(work->snapshot);
  if (ctx.haveId && fingerprint == ctx.state.globalAck()) return Outcome::OK;
  if (!ensureCounterId(ctx)) return Outcome::TRANSIENT;

  const size_t length = writeGlobal(sync.body(), work->snapshot, ctx);
  // Freed before the PUT: its TLS handshake needs the largest free block.
  work.reset();
  if (length == 0) return Outcome::TRANSIENT;
  JsonDocument response;
  const Outcome outcome = client.put(Endpoint::COUNTERS_GLOBAL, StatsUploader::GLOBAL_PATH, length, response);
  LOG_INF("RSU", "Global snapshot: outcome=%d", static_cast<int>(outcome));
  if (outcome != Outcome::OK) return outcome;
  return ctx.state.save(fingerprint, nullptr, 0) ? Outcome::OK : Outcome::TRANSIENT;
}

struct BookEntry {
  StatsCache::Book book;
  UploadState::BookAck ack;  // index, doc and fingerprint once acknowledged
  uint32_t dow[7];
  uint8_t dayCount;
  int32_t days[StatsUploader::MAX_DAILY];  // the newest local days with reading, unsorted
  uint32_t daySeconds[StatsUploader::MAX_DAILY];
};

struct BookBatch {
  BookEntry entries[StatsUploader::MAX_BATCH];
  SessionLogReader::Session session;
  size_t count;
};

struct Selection {
  BookBatch* batch;
  UploadState* state;
  uint32_t from;
  uint32_t index;
};

// Picks books from index `from` on whose fingerprint differs from the acknowledged one.
bool selectBook(const StatsCache::Book& book, void* context) {
  auto& s = *static_cast<Selection*>(context);
  const uint32_t index = s.index++;
  if (index < s.from) return true;
  uint8_t doc[UploadState::DOC_BYTES];
  if (!parseDoc(book.doc, doc)) return true;
  const uint32_t fingerprint = bookFingerprint(book);
  if (s.state->bookAck(index, doc) == fingerprint) return true;
  BookEntry& e = s.batch->entries[s.batch->count++];
  std::memset(&e, 0, sizeof(e));
  e.book = book;
  e.ack.index = index;
  std::memcpy(e.ack.doc, doc, sizeof(doc));
  e.ack.fingerprint = fingerprint;
  return s.batch->count < StatsUploader::MAX_BATCH;
}

BookEntry* findEntry(BookBatch& batch, const char* doc) {
  for (size_t i = 0; i < batch.count; i++) {
    if (strcasecmp(batch.entries[i].book.doc, doc) == 0) return &batch.entries[i];
  }
  return nullptr;
}

// Keeps the newest MAX_DAILY days: a day older than all of them once the list is full is dropped.
void addDay(BookEntry& e, const int32_t day, const uint32_t seconds) {
  for (size_t i = 0; i < e.dayCount; i++) {
    if (e.days[i] == day) {
      e.daySeconds[i] = addSaturated(e.daySeconds[i], seconds);
      return;
    }
  }
  size_t slot = e.dayCount;
  if (e.dayCount == StatsUploader::MAX_DAILY) {
    slot = 0;
    for (size_t i = 1; i < e.dayCount; i++) {
      if (e.days[i] < e.days[slot]) slot = i;
    }
    if (day < e.days[slot]) return;
  } else {
    e.dayCount++;
  }
  e.days[slot] = day;
  e.daySeconds[slot] = seconds;
}

// One log pass for the batch: weekday seconds and the newest days, dated sessions only, with the
// same day rule as the cache's tod.
bool collectActivity(BookBatch& batch) {
  SessionLogReader reader;
  if (!reader.open(0)) return false;
  SessionLogReader::Session& s = batch.session;
  while (reader.next(s)) {
    BookEntry* e = findEntry(batch, s.doc);
    if (!e) continue;
    const int32_t day = StatsMath::localDay(s.start, s.utcOffsetMinutes);
    if (day == StatsMath::NO_DAY) continue;
    uint32_t& dow = e->dow[StatsMath::weekday(day)];
    dow = addSaturated(dow, s.seconds);
    addDay(*e, day, s.seconds);
  }
  return true;
}

void sortDays(BookEntry& e) {
  for (size_t i = 1; i < e.dayCount; i++) {
    for (size_t j = i; j > 0 && e.days[j - 1] > e.days[j]; j--) {
      const int32_t day = e.days[j];
      e.days[j] = e.days[j - 1];
      e.days[j - 1] = day;
      const uint32_t seconds = e.daySeconds[j];
      e.daySeconds[j] = e.daySeconds[j - 1];
      e.daySeconds[j - 1] = seconds;
    }
  }
}

void writeItem(Writer& w, BookEntry& e, const Context& ctx) {
  const StatsCache::Book& b = e.book;
  w.add("{\"counter_id\":\"%s\",\"document\":\"%s\",\"title\":", ctx.counterId, b.doc);
  w.addString(b.title);
  const uint32_t avgForward = b.pages > 0 ? b.pagedSeconds / b.pages : 0;
  w.add(
      ",\"v\":%u,\"sessions\":%lu,\"seconds\":%lu,\"pages\":%lu,\"completed\":%s,\"avg_fwd\":%lu,\"pace_n\":%lu,"
      "\"eta\":0,\"start_manual\":false,\"finish_manual\":false,\"start_date\":%llu,\"finished_date\":%llu,",
      static_cast<unsigned>(StatsUploader::SNAPSHOT_V), static_cast<unsigned long>(b.sessions),
      static_cast<unsigned long>(b.seconds), static_cast<unsigned long>(b.pages), b.finished ? "true" : "false",
      static_cast<unsigned long>(avgForward), static_cast<unsigned long>(b.pages),
      static_cast<unsigned long long>(dayStart(b.firstDay)),
      static_cast<unsigned long long>(b.finished ? dayStart(b.finishDay) : 0));
  w.addCounts("tod", b.tod, StatsMath::TIME_OF_DAY_COUNT);
  w.add(",");
  w.addCounts("dow", e.dow, 7);
  w.add(",\"daily\":[");
  sortDays(e);
  for (size_t i = 0; i < e.dayCount; i++) {
    const time_t midnight = static_cast<time_t>(dayStart(e.days[i]));
    struct tm date = {};
    if (gmtime_r(&midnight, &date) == nullptr) {
      w.ok = false;
      return;
    }
    w.add("%s{\"date\":\"%04d-%02d-%02d\",\"seconds\":%lu,\"counter_id\":\"%s\"}", i ? "," : "", date.tm_year + 1900,
          date.tm_mon + 1, date.tm_mday, static_cast<unsigned long>(e.daySeconds[i]), ctx.counterId);
  }
  w.add("]}");
}

// Writes as many items as fit; returns their count, 0 when not even one fits.
size_t writeBooks(char* body, BookBatch& batch, const Context& ctx, size_t& length) {
  // Room for the closing "]}" and its NUL after the last item.
  Writer w{body, SyncRequest::BUFFER_SIZE - 2};
  w.add("{\"device_id\":");
  w.addString(ctx.deviceId.c_str());
  w.add(",\"device\":\"%s\",\"items\":[", StatsUploader::DEVICE_NAME);
  size_t written = 0;
  while (w.ok && written < batch.count) {
    const size_t mark = w.len;
    if (written > 0) w.add(",");
    writeItem(w, batch.entries[written], ctx);
    if (!w.ok) {
      w.len = mark;
      break;
    }
    written++;
  }
  if (written == 0) return 0;
  w.ok = true;
  w.cap = SyncRequest::BUFFER_SIZE;
  w.add("]}");
  length = w.len;
  return w.ok ? written : 0;
}

Outcome uploadBooks(SyncRequest& sync, StatsSyncClient& client, Context& ctx) {
  // Kept through the PUT; the batch itself is freed before it.
  const auto acks = makeUniqueNoThrow<UploadState::BookAck[]>(StatsUploader::MAX_BATCH);
  if (!acks) {
    LOG_ERR("RSU", "No memory for a book batch");
    return Outcome::TRANSIENT;
  }
  uint32_t from = 0;
  for (size_t round = 0; round < StatsUploader::MAX_BOOK_BATCHES; round++) {
    auto batch = makeUniqueNoThrow<BookBatch>();
    if (!batch) {
      LOG_ERR("RSU", "No memory for a book batch");
      return Outcome::TRANSIENT;
    }
    batch->count = 0;
    Selection selection{batch.get(), &ctx.state, from, 0};
    if (!StatsCache::forEachBook(selectBook, &selection)) {
      LOG_ERR("RSU", "Stats cache books unreadable");
      return Outcome::TRANSIENT;
    }
    if (batch->count == 0) return Outcome::OK;
    if (!ensureCounterId(ctx)) return Outcome::TRANSIENT;
    if (!collectActivity(*batch)) {
      LOG_ERR("RSU", "Session log unreadable");
      return Outcome::TRANSIENT;
    }
    size_t length = 0;
    const size_t sent = writeBooks(sync.body(), *batch, ctx, length);
    if (sent == 0) return Outcome::TRANSIENT;
    for (size_t i = 0; i < sent; i++) acks[i] = batch->entries[i].ack;
    // Items left out for space go first in the next batch.
    const uint32_t next = sent < batch->count ? batch->entries[sent].ack.index : acks[sent - 1].index + 1;
    // Freed before the PUT: its TLS handshake needs the largest free block.
    batch.reset();

    JsonDocument response;
    const Outcome outcome = client.put(Endpoint::COUNTERS_BOOKS, StatsUploader::BOOKS_PATH, length, response);
    LOG_INF("RSU", "Book batch of %u: outcome=%d", static_cast<unsigned>(sent), static_cast<int>(outcome));
    if (outcome != Outcome::OK) return outcome;
    if (!ctx.state.save(ctx.state.globalAck(), acks.get(), sent)) return Outcome::TRANSIENT;
    from = next;
  }
  return Outcome::OK;
}

uint8_t markBit(const Endpoint endpoint) { return static_cast<uint8_t>(1u << static_cast<uint8_t>(endpoint)); }

// Keeps the result of an upload run for the All Devices screen, for this sync account. The
// clock time is 0 when the clock is not set.
void recordResult(const UploadState::Result result, const std::string& account) {
  const int64_t now = readingSessionLog::clockNow();
  const uint32_t at = now > 0 && now <= UINT32_MAX ? static_cast<uint32_t>(now) : 0;
  UploadState::recordResult(result, at, account);
}

// skipped: StatsSyncClient::Unsupported bits of endpoints the client will skip, so their snapshots
// are not built at all. A run records its result: a failure, or an upload when either endpoint
// accepted. A run where nothing was tried (both endpoints unsupported) keeps the previous record.
Outcome run(SyncRequest& sync, StatsSyncClient& client, const int32_t today, const uint8_t skipped) {
  const bool global = !(skipped & markBit(Endpoint::COUNTERS_GLOBAL));
  const bool books = !(skipped & markBit(Endpoint::COUNTERS_BOOKS));
  if (!global && !books) return Outcome::UNSUPPORTED;
  if (StatsCache::update() == StatsCache::UpdateResult::FAILED) {
    LOG_ERR("RSU", "Stats cache update failed: uploading its last complete state");
  }
  Context ctx;
  ctx.account = SyncRequest::account();
  switch (ctx.state.load(ctx.account)) {
    case UploadState::Load::UNREADABLE:
      recordResult(UploadState::Result::FAILED, ctx.account);
      return Outcome::TRANSIENT;
    case UploadState::Load::READY:
      ctx.haveId = true;
      break;
    case UploadState::Load::NONE:
      break;
  }
  ctx.deviceId = statsDeviceId::get();

  const Outcome globalOutcome = global ? uploadGlobal(sync, client, ctx, today) : Outcome::UNSUPPORTED;
  if (globalOutcome != Outcome::OK && globalOutcome != Outcome::UNSUPPORTED) {
    recordResult(UploadState::Result::FAILED, ctx.account);
    return globalOutcome;
  }
  const Outcome booksOutcome = books ? uploadBooks(sync, client, ctx) : Outcome::UNSUPPORTED;
  if (booksOutcome != Outcome::OK && booksOutcome != Outcome::UNSUPPORTED) {
    recordResult(UploadState::Result::FAILED, ctx.account);
  } else if (globalOutcome == Outcome::OK || booksOutcome == Outcome::OK) {
    recordResult(UploadState::Result::UPLOADED, ctx.account);
  }
  return globalOutcome != Outcome::OK ? globalOutcome : booksOutcome;
}
}  // namespace

StatsSyncClient::Outcome StatsUploader::upload(SyncRequest& sync, StatsSyncClient& client, const int32_t today) {
  return run(sync, client, today, 0);
}

namespace {
// Today from the time state: trusted or estimated, so an estimated day is sent too. NO_DAY while never synced.
// A manual time sets the day. Otherwise a chip with a date keeps its day, as before: time() can differ from it.
int32_t todayNow() {
  const timeState::Info info = timeState::now();
  int64_t chip = 0;
  if (!info.manual && timeState::chipEpoch(chip)) return StatsMath::today(chip);
  return StatsMath::today(info.knownNow);
}
}  // namespace

StatsSyncClient::Outcome StatsUploader::upload(SyncRequest& sync, StatsSyncClient& client) {
  return upload(sync, client, todayNow());
}

void StatsUploader::uploadAfterSessions(SyncRequest& sync) {
  StatsSyncClient client(sync, true, StatsSyncClient::Mode::SLEEP);
  // SLEEP skips marked endpoints, so their snapshots are not built either.
  [[maybe_unused]] const Outcome outcome = run(sync, client, todayNow(), StatsSyncClient::Unsupported::load());
  LOG_INF("RSU", "Stats upload after sessions: outcome=%d", static_cast<int>(outcome));
}

#endif
