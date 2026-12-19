#if CROSSMX_READING_STATS

#include "StatsCache.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdlib>
#include <cstring>

#include "PageSidecar.h"

namespace StatsCache {
namespace {

using StatsMath::NO_DAY;

constexpr size_t KEY_SIZE = 16;
constexpr size_t TITLE_SIZE = SessionLogReader::MAX_TITLE_BYTES;
constexpr int32_t WINDOW_DAYS = static_cast<int32_t>(StatsMath::HISTORY_DAYS);
constexpr size_t DAYS_PER_CHUNK = BOOK_RECORD_SIZE / DAY_RECORD_SIZE;
static_assert(HEADER_SIZE <= BOOK_RECORD_SIZE, "one buffer holds a header, a book or a day chunk");

void putU16(uint8_t* p, const uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
void putU32(uint8_t* p, const uint32_t v) {
  for (size_t i = 0; i < 4; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
void putU64(uint8_t* p, const uint64_t v) {
  for (size_t i = 0; i < 8; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
void putI32(uint8_t* p, const int32_t v) { putU32(p, static_cast<uint32_t>(v)); }
uint16_t getU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t getU32(const uint8_t* p) {
  return uint32_t{p[0]} | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24;
}
uint64_t getU64(const uint8_t* p) { return uint64_t{getU32(p)} | uint64_t{getU32(p + 4)} << 32; }
int32_t getI32(const uint8_t* p) { return static_cast<int32_t>(getU32(p)); }

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseDoc(const char* doc, uint8_t key[KEY_SIZE]) {
  if (strlen(doc) != SessionLogReader::DOC_ID_LENGTH) return false;
  for (size_t i = 0; i < KEY_SIZE; i++) {
    const int hi = hexValue(doc[i * 2]);
    const int lo = hexValue(doc[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    key[i] = static_cast<uint8_t>(hi << 4 | lo);
  }
  return true;
}

void formatDoc(const uint8_t key[KEY_SIZE], char* out) {
  static const char DIGITS[] = "0123456789abcdef";
  for (size_t i = 0; i < KEY_SIZE; i++) {
    out[i * 2] = DIGITS[key[i] >> 4];
    out[i * 2 + 1] = DIGITS[key[i] & 15];
  }
  out[KEY_SIZE * 2] = '\0';
}

int32_t minDay(const int32_t a, const int32_t b) {
  if (a == NO_DAY) return b;
  if (b == NO_DAY) return a;
  return a < b ? a : b;
}
int32_t maxDay(const int32_t a, const int32_t b) { return a > b ? a : b; }

void resetSummary(Summary& s) {
  std::memset(&s, 0, sizeof(s));
  s.firstDay = NO_DAY;
  s.lastDay = NO_DAY;
}

void resetBook(Book& b) {
  std::memset(&b, 0, sizeof(b));
  b.firstDay = NO_DAY;
  b.lastDay = NO_DAY;
  b.finishDay = NO_DAY;
  b.newestWeek = NO_DAY;
}

// Index of day in the sorted day records, or of the first later day.
size_t lowerBound(const Summary& s, const int32_t day) {
  size_t lo = 0;
  size_t hi = s.dayCount;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    if (s.days[mid] < day) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

bool hasDay(const Summary& s, const int32_t day) {
  if (day < 0) return false;
  const size_t i = lowerBound(s, day);
  return i < s.dayCount && s.days[i] == day;
}

uint32_t secondsOn(const Summary& s, const int32_t day) {
  if (day < 0) return 0;
  const size_t i = lowerBound(s, day);
  return (i < s.dayCount && s.days[i] == day) ? s.daySeconds[i] : 0;
}

// Longest run of consecutive reading days within from..to.
uint32_t longestRunIn(const Summary& s, const int32_t from, const int32_t to) {
  uint32_t best = 0;
  uint32_t run = 0;
  int32_t previous = NO_DAY;
  for (size_t i = lowerBound(s, from < 0 ? 0 : from); i < s.dayCount && s.days[i] <= to; i++) {
    run = (run > 0 && s.days[i] == previous + 1) ? run + 1 : 1;
    previous = s.days[i];
    if (run > best) best = run;
  }
  return best;
}

// Consecutive kept days ending at day (0 when day is not kept).
uint32_t runEndingAt(const Summary& s, const int32_t day) {
  if (day < 0) return 0;
  size_t i = lowerBound(s, day);
  if (i >= s.dayCount || s.days[i] != day) return 0;
  uint32_t run = 1;
  while (i > 0 && s.days[i - 1] + 1 == s.days[i]) {
    run++;
    i--;
  }
  return run;
}

// Keeps the newest MAX_DAYS days: when full, a day older than all of them is dropped.
void addDay(Summary& s, const int32_t day, const uint32_t seconds) {
  size_t i = lowerBound(s, day);
  if (i < s.dayCount && s.days[i] == day) {
    s.daySeconds[i] += seconds;
    return;
  }
  if (s.dayCount == MAX_DAYS) {
    if (i == 0) return;
    // Drop the oldest day and insert before the later ones.
    i--;
    std::memmove(s.days, s.days + 1, i * sizeof(s.days[0]));
    std::memmove(s.daySeconds, s.daySeconds + 1, i * sizeof(s.daySeconds[0]));
  } else {
    std::memmove(s.days + i + 1, s.days + i, (s.dayCount - i) * sizeof(s.days[0]));
    std::memmove(s.daySeconds + i + 1, s.daySeconds + i, (s.dayCount - i) * sizeof(s.daySeconds[0]));
    s.dayCount++;
  }
  s.days[i] = static_cast<uint16_t>(day);
  s.daySeconds[i] = seconds;
  s.readingDays++;
}

// Same rules as StatsMath::Accumulator::add, without the clock.
void addSession(Summary& s, const SessionLogReader::Session& session, const int32_t day, const bool pagesKnown,
                const uint16_t pages) {
  s.sessions++;
  s.seconds += session.seconds;
  if (session.seconds > s.longestSessionSeconds) s.longestSessionSeconds = session.seconds;
  if (pagesKnown) {
    s.pages += pages;
    s.pagedSeconds += session.seconds;
  }
  if (day == NO_DAY) {
    s.undatedSessions++;
    return;
  }
  s.firstDay = minDay(s.firstDay, day);
  s.tod[StatsMath::timeOfDay(StatsMath::localHour(session.start, session.utcOffsetMinutes))] += session.seconds;
  s.dow[StatsMath::weekday(day)] += session.seconds;
  addDay(s, day, session.seconds);
  if (s.lastDay == NO_DAY || day > s.lastDay) {
    s.run = (s.lastDay != NO_DAY && day == s.lastDay + 1) ? s.run + 1 : 1;
    if (s.run > s.longestRun) s.longestRun = s.run;
    s.lastDay = day;
  } else if (day < s.lastDay) {
    // A line dated late (a held session published after newer ones) can fill a gap: count the
    // runs again from the kept days.
    s.run = runEndingAt(s, s.lastDay);
    const uint32_t kept = longestRunIn(s, 0, s.lastDay);
    if (kept > s.longestRun) s.longestRun = kept;
  }
}

void addWeekSeconds(Book& b, const int32_t monday, const uint32_t seconds) {
  if (b.newestWeek == NO_DAY || monday > b.newestWeek) {
    const size_t shift = b.newestWeek == NO_DAY ? BOOK_WEEKS : static_cast<size_t>((monday - b.newestWeek) / 7);
    if (shift >= BOOK_WEEKS) {
      std::memset(b.weekSeconds, 0, sizeof(b.weekSeconds));
    } else {
      std::memmove(b.weekSeconds, b.weekSeconds + shift, (BOOK_WEEKS - shift) * sizeof(b.weekSeconds[0]));
      std::memset(b.weekSeconds + BOOK_WEEKS - shift, 0, shift * sizeof(b.weekSeconds[0]));
    }
    b.newestWeek = monday;
  }
  const int32_t back = (b.newestWeek - monday) / 7;
  if (back >= static_cast<int32_t>(BOOK_WEEKS)) return;
  b.weekSeconds[BOOK_WEEKS - 1 - back] += seconds;
}

// In a pending change, finished and finishDay describe the first finishing session of the batch.
void addToBook(Book& b, const SessionLogReader::Session& session, const int32_t day, const bool pagesKnown,
               const uint16_t pages) {
  b.sessions++;
  b.seconds += session.seconds;
  if (pagesKnown) {
    b.pages += pages;
    b.pagedSeconds += session.seconds;
  }
  if (session.title[0] != '\0') std::memcpy(b.title, session.title, sizeof(b.title));
  b.lastToBp = session.toBp;
  if (!b.finished && session.fromBp < StatsMath::FINISHED_BP && session.toBp == StatsMath::FINISHED_BP) {
    b.finished = true;
    b.finishDay = day;
  }
  if (day == NO_DAY) return;
  b.firstDay = minDay(b.firstDay, day);
  b.lastDay = maxDay(b.lastDay, day);
  b.tod[StatsMath::timeOfDay(StatsMath::localHour(session.start, session.utcOffsetMinutes))] += session.seconds;
  addWeekSeconds(b, day - StatsMath::weekday(day), session.seconds);
}

// Adds the later sessions in change to base. Returns true when they finished the book.
bool mergeBook(Book& base, const Book& change) {
  base.sessions += change.sessions;
  base.seconds += change.seconds;
  base.pages += change.pages;
  base.pagedSeconds += change.pagedSeconds;
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) base.tod[i] += change.tod[i];
  if (change.title[0] != '\0') std::memcpy(base.title, change.title, sizeof(base.title));
  base.lastToBp = change.lastToBp;
  base.firstDay = minDay(base.firstDay, change.firstDay);
  base.lastDay = maxDay(base.lastDay, change.lastDay);
  for (size_t i = 0; i < BOOK_WEEKS; i++) {
    if (change.weekSeconds[i] == 0) continue;
    addWeekSeconds(base, change.newestWeek - static_cast<int32_t>(7 * (BOOK_WEEKS - 1 - i)), change.weekSeconds[i]);
  }
  if (base.finished || !change.finished) return false;
  base.finished = true;
  base.finishDay = change.finishDay;
  return true;
}

void encodeHeader(const Summary& s, uint8_t* h) {
  std::memset(h, 0, HEADER_SIZE);
  h[0] = VERSION;
  putU32(h + 4, s.logOffset);
  putU32(h + 8, s.logSize);
  putU32(h + 12, s.sessions);
  putU64(h + 16, s.seconds);
  putU32(h + 24, s.longestSessionSeconds);
  putU32(h + 28, s.pages);
  putU64(h + 32, s.pagedSeconds);
  putU32(h + 40, s.undatedSessions);
  putU32(h + 44, s.booksFinished);
  putU32(h + 48, s.readingDays);
  putI32(h + 52, s.firstDay);
  putI32(h + 56, s.lastDay);
  putU32(h + 60, s.run);
  putU32(h + 64, s.longestRun);
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) putU32(h + 68 + 4 * i, s.tod[i]);
  for (size_t i = 0; i < 7; i++) putU32(h + 84 + 4 * i, s.dow[i]);
  putU32(h + 112, s.bookCount);
  putU16(h + 116, s.dayCount);
  putU32(h + 120, s.tzRule);
}

// Fills the header fields of s; false for another version or impossible counts.
bool decodeHeader(const uint8_t* h, Summary& s) {
  if (h[0] != VERSION) return false;
  s.logOffset = getU32(h + 4);
  s.logSize = getU32(h + 8);
  s.sessions = getU32(h + 12);
  s.seconds = getU64(h + 16);
  s.longestSessionSeconds = getU32(h + 24);
  s.pages = getU32(h + 28);
  s.pagedSeconds = getU64(h + 32);
  s.undatedSessions = getU32(h + 40);
  s.booksFinished = getU32(h + 44);
  s.readingDays = getU32(h + 48);
  s.firstDay = getI32(h + 52);
  s.lastDay = getI32(h + 56);
  s.run = getU32(h + 60);
  s.longestRun = getU32(h + 64);
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) s.tod[i] = getU32(h + 68 + 4 * i);
  for (size_t i = 0; i < 7; i++) s.dow[i] = getU32(h + 84 + 4 * i);
  s.bookCount = getU32(h + 112);
  s.dayCount = getU16(h + 116);
  s.tzRule = getU32(h + 120);
  return s.dayCount <= MAX_DAYS && s.logOffset <= s.logSize;
}

void encodeBook(const Book& b, const uint8_t key[KEY_SIZE], uint8_t* r) {
  std::memset(r, 0, BOOK_RECORD_SIZE);
  std::memcpy(r, key, KEY_SIZE);
  std::memcpy(r + 16, b.title, strnlen(b.title, TITLE_SIZE));
  putI32(r + 96, b.firstDay);
  putI32(r + 100, b.lastDay);
  putI32(r + 104, b.finishDay);
  putU32(r + 108, b.sessions);
  putU32(r + 112, b.seconds);
  putU32(r + 116, b.pages);
  putU32(r + 120, b.pagedSeconds);
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) putU32(r + 124 + 4 * i, b.tod[i]);
  putI32(r + 140, b.newestWeek);
  for (size_t i = 0; i < BOOK_WEEKS; i++) putU32(r + 144 + 4 * i, b.weekSeconds[i]);
  putU16(r + 176, b.lastToBp);
  r[178] = b.finished ? 1 : 0;
}

void decodeBook(const uint8_t* r, Book& b) {
  formatDoc(r, b.doc);
  std::memcpy(b.title, r + 16, TITLE_SIZE);
  b.title[TITLE_SIZE] = '\0';
  b.firstDay = getI32(r + 96);
  b.lastDay = getI32(r + 100);
  b.finishDay = getI32(r + 104);
  b.sessions = getU32(r + 108);
  b.seconds = getU32(r + 112);
  b.pages = getU32(r + 116);
  b.pagedSeconds = getU32(r + 120);
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) b.tod[i] = getU32(r + 124 + 4 * i);
  b.newestWeek = getI32(r + 140);
  for (size_t i = 0; i < BOOK_WEEKS; i++) b.weekSeconds[i] = getU32(r + 144 + 4 * i);
  b.lastToBp = getU16(r + 176);
  b.finished = (r[178] & 1) != 0;
}

// Opens the cache and checks its version and size. h receives the header bytes;
// booksOffset is where book 0 starts.
bool openCache(HalFile& file, uint8_t h[HEADER_SIZE], size_t& booksOffset, uint32_t& bookCount) {
  if (!Storage.exists(PATH)) return false;
  file = Storage.open(PATH);
  if (!file) return false;
  if (file.read(h, HEADER_SIZE) != static_cast<int>(HEADER_SIZE) || h[0] != VERSION) return false;
  const uint16_t dayCount = getU16(h + 116);
  if (dayCount > MAX_DAYS) return false;
  bookCount = getU32(h + 112);
  booksOffset = HEADER_SIZE + size_t{dayCount} * DAY_RECORD_SIZE;
  const size_t size = file.size();
  if (size < booksOffset) return false;
  const size_t bookBytes = size - booksOffset;
  return bookBytes % BOOK_RECORD_SIZE == 0 && bookBytes / BOOK_RECORD_SIZE == bookCount;
}

// Calls visit(record) for each raw book record until it returns false.
template <typename Visit>
bool scanBooks(Visit visit) {
  HalFile file;
  uint8_t buf[BOOK_RECORD_SIZE];
  size_t booksOffset = 0;
  uint32_t bookCount = 0;
  if (!openCache(file, buf, booksOffset, bookCount) || !file.seek(booksOffset)) return false;
  for (uint32_t i = 0; i < bookCount; i++) {
    if (file.read(buf, BOOK_RECORD_SIZE) != static_cast<int>(BOOK_RECORD_SIZE)) return false;
    if (!visit(buf)) break;
  }
  return true;
}

// Book changes of one write, keyed by binary doc id.
struct Pending {
  uint8_t key[KEY_SIZE];
  Book book;
};

struct Work {
  Summary summary;
  Pending pending[PENDING_BOOKS];
  size_t pendingCount;
  bool haveBase;  // PATH holds the books that summary counts
  size_t baseBooksOffset;
  // Scratch for flush, kept off the task stack.
  Book base;
  uint8_t record[BOOK_RECORD_SIZE];
  // Page lookups for a rebuild, which reads every session.
  PageSidecar::Cursor pages;
};
static_assert(sizeof(Work) <= 8704, "update() heap budget in StatsCache.h");

Pending* findPending(Work& w, const uint8_t key[KEY_SIZE]) {
  for (size_t i = 0; i < w.pendingCount; i++) {
    if (std::memcmp(w.pending[i].key, key, KEY_SIZE) == 0) return &w.pending[i];
  }
  return nullptr;
}

bool writeAll(HalFile& file, const uint8_t* data, const size_t size) { return file.write(data, size) == size; }

// Writes summary, its days and the base books merged with the pending changes to
// TEMP_PATH, then moves it over PATH.
bool flush(Work& w, const uint32_t logOffset, const uint32_t logSize) {
  Summary& s = w.summary;
  Storage.mkdir("/.crosspoint");
  HalFile out = Storage.open(TEMP_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!out) return false;
  uint8_t* const buf = w.record;
  std::memset(buf, 0, BOOK_RECORD_SIZE);
  // The header goes last, once the book count is known.
  if (!writeAll(out, buf, HEADER_SIZE)) return false;
  for (size_t first = 0; first < s.dayCount; first += DAYS_PER_CHUNK) {
    const size_t n = s.dayCount - first < DAYS_PER_CHUNK ? s.dayCount - first : DAYS_PER_CHUNK;
    for (size_t i = 0; i < n; i++) {
      putU16(buf + i * DAY_RECORD_SIZE, s.days[first + i]);
      putU32(buf + i * DAY_RECORD_SIZE + 2, s.daySeconds[first + i]);
    }
    if (!writeAll(out, buf, n * DAY_RECORD_SIZE)) return false;
  }

  bool merged[PENDING_BOOKS] = {};
  uint32_t count = 0;
  uint32_t newlyFinished = 0;
  if (w.haveBase && s.bookCount > 0) {
    HalFile in = Storage.open(PATH);
    if (!in || !in.seek(w.baseBooksOffset)) return false;
    for (uint32_t i = 0; i < s.bookCount; i++) {
      if (in.read(buf, BOOK_RECORD_SIZE) != static_cast<int>(BOOK_RECORD_SIZE)) return false;
      if (Pending* p = findPending(w, buf)) {
        decodeBook(buf, w.base);
        if (mergeBook(w.base, p->book)) newlyFinished++;
        encodeBook(w.base, p->key, buf);
        merged[p - w.pending] = true;
      }
      if (!writeAll(out, buf, BOOK_RECORD_SIZE)) return false;
      count++;
    }
  }
  for (size_t i = 0; i < w.pendingCount; i++) {
    if (merged[i]) continue;
    if (w.pending[i].book.finished) newlyFinished++;
    encodeBook(w.pending[i].book, w.pending[i].key, buf);
    if (!writeAll(out, buf, BOOK_RECORD_SIZE)) return false;
    count++;
  }

  s.booksFinished += newlyFinished;
  s.bookCount = count;
  s.logOffset = logOffset;
  s.logSize = logSize;
  encodeHeader(s, buf);
  if (!out.seek(0) || !writeAll(out, buf, HEADER_SIZE)) return false;
  if (!out.close() || !Storage.replaceFile(TEMP_PATH, PATH)) return false;
  w.pendingCount = 0;
  w.haveBase = true;
  w.baseBooksOffset = HEADER_SIZE + size_t{s.dayCount} * DAY_RECORD_SIZE;
  return true;
}

// The log can grow while it is read; keep the stored size at least the offset, as load() requires.
uint32_t storedLogSize(const size_t consumed, const size_t logSize) {
  return static_cast<uint32_t>(consumed > logSize ? consumed : logSize);
}

UpdateResult failed() {
  LOG_ERR("RSC", "Failed to update the stats cache");
  return UpdateResult::FAILED;
}

}  // namespace

StatsMath::Totals Summary::totals() const {
  StatsMath::Totals t;
  t.sessions = sessions;
  t.seconds = seconds;
  t.avgSessionSeconds = sessions ? static_cast<uint32_t>(seconds / sessions) : 0;
  t.longestSessionSeconds = longestSessionSeconds;
  t.booksFinished = booksFinished;
  t.pages = pages;
  if (pagedSeconds > 0) {
    const uint64_t tenths = uint64_t{pages} * 600 / pagedSeconds;
    t.pagesPerMinuteTenths = tenths > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(tenths);
  }
  t.undatedSessions = undatedSessions;
  t.readingDays = readingDays;
  t.firstDay = firstDay;
  return t;
}

bool Summary::screenDays(const bool hasClockChip, const int32_t today, StatsMath::ScreenDays& out) const {
  if (!hasClockChip || today == NO_DAY) return false;
  out = StatsMath::ScreenDays{};
  const int32_t firstRecent = today - static_cast<int32_t>(StatsMath::RECENT_DAYS - 1);
  uint64_t sum = 0;
  for (size_t i = 0; i < StatsMath::RECENT_DAYS; i++) {
    out.lastDaysSeconds[i] = secondsOn(*this, firstRecent + static_cast<int32_t>(i));
    sum += out.lastDaysSeconds[i];
  }
  out.todaySeconds = out.lastDaysSeconds[StatsMath::RECENT_DAYS - 1];
  out.sevenDayAvgSeconds = static_cast<uint32_t>(sum / StatsMath::RECENT_DAYS);
  const int32_t monday = today - StatsMath::weekday(today);
  for (int32_t d = monday; d <= today; d++) out.thisWeekSeconds += out.lastDaysSeconds[d - firstRecent];

  const int32_t oldest = today - (WINDOW_DAYS - 1);
  uint32_t current = 0;
  for (int32_t d = hasDay(*this, today) ? today : today - 1; d >= oldest && hasDay(*this, d); d--) current++;
  out.currentStreak = current;
  uint32_t longest = longestRun;
  const uint32_t windowRun = longestRunIn(*this, oldest, today);
  if (windowRun > longest) longest = windowRun;
  if (current > longest) longest = current;
  out.longestStreak = longest;

  std::memcpy(out.tod, tod, sizeof(tod));
  std::memcpy(out.dow, dow, sizeof(dow));
  const int32_t firstCalendarDay = monday - static_cast<int32_t>(StatsMath::CALENDAR_DAYS - 7);
  for (size_t i = 0; i < StatsMath::CALENDAR_DAYS; i++) {
    const int32_t d = firstCalendarDay + static_cast<int32_t>(i);
    out.calendar[i] = (d <= today && hasDay(*this, d)) ? 1 : 0;
  }
  return true;
}

void Summary::snapshot(const int32_t today, StatsMath::Snapshot& out) const {
  out = StatsMath::Snapshot{};
  out.sessions = sessions;
  out.seconds = seconds;
  out.pages = pages;
  out.completed = booksFinished;
  std::memcpy(out.tod, tod, sizeof(tod));
  std::memcpy(out.dow, dow, sizeof(dow));
  const int32_t anchor = today != NO_DAY ? today : (dayCount > 0 ? days[dayCount - 1] : NO_DAY);
  out.anchorDay = anchor;
  out.streak = longestRun;
  if (anchor != NO_DAY) {
    const int32_t oldest = anchor - (WINDOW_DAYS - 1);
    const uint32_t windowRun = longestRunIn(*this, oldest, anchor);
    if (windowRun > out.streak) out.streak = windowRun;
    for (size_t i = lowerBound(*this, oldest < 0 ? 0 : oldest); i < dayCount && days[i] <= anchor; i++) {
      const size_t n = static_cast<size_t>(anchor - days[i]);
      out.history[n / 8] |= static_cast<uint8_t>(1u << (n % 8));
    }
  }
  StatsMath::encodeBase64(out.history, StatsMath::HISTORY_BYTES, out.historyB64, StatsMath::HISTORY_B64_SIZE);
}

uint32_t tzRule() {
  // FNV-1a of the TZ rule (HalClock::setTimezone); an unset rule hashes like an empty one.
  const char* tz = std::getenv("TZ");
  uint32_t hash = 2166136261u;
  for (const char* c = tz ? tz : ""; *c != '\0'; c++) {
    hash ^= static_cast<uint8_t>(*c);
    hash *= 16777619u;
  }
  return hash;
}

UpdateResult update() {
  auto work = makeUniqueNoThrow<Work>();
  if (!work) {
    LOG_ERR("RSC", "No memory for the stats cache update");
    return UpdateResult::FAILED;
  }
  Work& w = *work;
  const uint32_t rule = tzRule();
  bool rebuild = !load(w.summary);
  if (!rebuild && w.summary.tzRule != rule) {
    // Built under another timezone rule: count everything again under this one.
    rebuild = true;
    resetSummary(w.summary);
  }
  SessionLogReader reader;
  if (!reader.open(rebuild ? 0 : w.summary.logOffset)) return failed();
  if (!rebuild && (reader.restarted() || reader.logSize() < w.summary.logSize)) {
    // The log was replaced: what the cache counted is gone.
    rebuild = true;
    resetSummary(w.summary);
    if (!reader.open(0)) return failed();
  }
  w.summary.tzRule = rule;
  w.haveBase = !rebuild;
  // An update reads only new sessions and a find() per session is cheap; a
  // rebuild reads them all, so it reads the sidecar through the cursor.
  if (rebuild) w.pages.open();
  w.baseBooksOffset = HEADER_SIZE + size_t{w.summary.dayCount} * DAY_RECORD_SIZE;
  const size_t startOffset = reader.offset();

  bool wrote = false;
  SessionLogReader::Session session;
  size_t consumed = startOffset;
  while (reader.next(session)) {
    uint8_t key[KEY_SIZE];
    if (!parseDoc(session.doc, key)) continue;
    Pending* p = findPending(w, key);
    if (!p) {
      if (w.pendingCount == PENDING_BOOKS) {
        // Write what came before this session, then start a new batch with it.
        if (!flush(w, static_cast<uint32_t>(consumed), storedLogSize(consumed, reader.logSize()))) return failed();
        wrote = true;
      }
      p = &w.pending[w.pendingCount++];
      std::memcpy(p->key, key, KEY_SIZE);
      resetBook(p->book);
    }
    const int32_t day = StatsMath::localDay(session.start, session.utcOffsetMinutes);
    uint16_t pages = 0;
    const bool pagesKnown = rebuild ? w.pages.find(session.start, pages) : PageSidecar::find(session.start, pages);
    addSession(w.summary, session, day, pagesKnown, pages);
    addToBook(p->book, session, day, pagesKnown, pages);
    consumed = reader.offset();
  }
  // Also step over bad lines after the last session.
  consumed = reader.offset();
  if (rebuild || consumed != startOffset || w.pendingCount > 0) {
    if (!flush(w, static_cast<uint32_t>(consumed), storedLogSize(consumed, reader.logSize()))) return failed();
    wrote = true;
  }
  if (!wrote) return UpdateResult::UNCHANGED;
  return rebuild ? UpdateResult::REBUILT : UpdateResult::UPDATED;
}

void addOverlay(Summary& summary, const int64_t start, const uint32_t seconds, const int16_t utcOffsetMinutes,
                const bool pagesKnown, const uint16_t pages) {
  SessionLogReader::Session session{};
  session.start = start;
  session.seconds = seconds;
  session.utcOffsetMinutes = utcOffsetMinutes;
  const int32_t day = start > 0 ? StatsMath::localDay(start, utcOffsetMinutes) : NO_DAY;
  addSession(summary, session, day, pagesKnown, pages);
}

bool load(Summary& out) {
  resetSummary(out);
  HalFile file;
  uint8_t buf[DAYS_PER_CHUNK * DAY_RECORD_SIZE];  // header first, then day chunks
  size_t booksOffset = 0;
  uint32_t bookCount = 0;
  if (!openCache(file, buf, booksOffset, bookCount) || !decodeHeader(buf, out)) {
    resetSummary(out);
    return false;
  }
  bool ok = true;
  for (size_t first = 0; ok && first < out.dayCount; first += DAYS_PER_CHUNK) {
    const size_t n = out.dayCount - first < DAYS_PER_CHUNK ? out.dayCount - first : DAYS_PER_CHUNK;
    ok = file.read(buf, n * DAY_RECORD_SIZE) == static_cast<int>(n * DAY_RECORD_SIZE);
    for (size_t i = 0; ok && i < n; i++) {
      const size_t at = first + i;
      out.days[at] = getU16(buf + i * DAY_RECORD_SIZE);
      out.daySeconds[at] = getU32(buf + i * DAY_RECORD_SIZE + 2);
      ok = at == 0 || out.days[at] > out.days[at - 1];
    }
  }
  if (!ok) resetSummary(out);
  return ok;
}

bool readBook(const size_t index, Book& out) {
  HalFile file;
  uint8_t buf[BOOK_RECORD_SIZE];
  size_t booksOffset = 0;
  uint32_t bookCount = 0;
  if (!openCache(file, buf, booksOffset, bookCount) || index >= bookCount) return false;
  if (!file.seek(booksOffset + index * BOOK_RECORD_SIZE)) return false;
  if (file.read(buf, BOOK_RECORD_SIZE) != static_cast<int>(BOOK_RECORD_SIZE)) return false;
  decodeBook(buf, out);
  return true;
}

bool findBook(const char* doc, Book& out) {
  uint8_t key[KEY_SIZE];
  if (!doc || !parseDoc(doc, key)) return false;
  bool found = false;
  const bool read = scanBooks([&](const uint8_t* record) {
    if (std::memcmp(record, key, KEY_SIZE) != 0) return true;
    decodeBook(record, out);
    found = true;
    return false;
  });
  return read && found;
}

bool forEachBook(bool (*visit)(const Book& book, void* context), void* context) {
  Book book;
  return scanBooks([&](const uint8_t* record) {
    decodeBook(record, book);
    return visit(book, context);
  });
}

}  // namespace StatsCache

#endif
