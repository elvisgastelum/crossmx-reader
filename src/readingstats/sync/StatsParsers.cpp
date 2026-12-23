#if CROSSMX_READING_STATS

#include "StatsParsers.h"

#include <ArduinoJson.h>
#include <Logging.h>
#include <Utf8.h>
#include <strings.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

#include "ProgressTitles.h"
#include "sync/SyncRequest.h"

namespace statsParsers {
namespace {
static_assert(SUMMARY_MAX_BODY < SyncRequest::BUFFER_SIZE && OVERVIEW_MAX_BODY < SyncRequest::BUFFER_SIZE &&
                  ACTIVITY_MAX_BODY < SyncRequest::BUFFER_SIZE && BOOK_ACTIVITY_MAX_BODY < SyncRequest::BUFFER_SIZE &&
                  DEVICE_STATS_MAX_BODY < SyncRequest::BUFFER_SIZE &&
                  DEVICE_BOOKS_MAX_BODY < SyncRequest::BUFFER_SIZE &&
                  PROGRESS_TITLES_MAX_BODY < SyncRequest::BUFFER_SIZE,
              "a stats body must fit the SyncRequest buffer with its terminator");
static_assert(std::is_trivially_copyable<Summary>::value && std::is_trivially_copyable<Overview>::value &&
                  std::is_trivially_copyable<Activity>::value && std::is_trivially_copyable<BookActivity>::value &&
                  std::is_trivially_copyable<DeviceStats>::value && std::is_trivially_copyable<DeviceBooks>::value &&
                  std::is_trivially_copyable<DeviceDays>::value,
              "results are cleared with memset");

// Deepest nesting each body needs, the root object being 1. Values the filter skips still count.
constexpr uint8_t SUMMARY_NESTING = 3;        // devices[] items
constexpr uint8_t OVERVIEW_NESTING = 2;       // flat, plus a "bookorbit" object
constexpr uint8_t ACTIVITY_NESTING = 5;       // days[] items hold a books[] list of objects
constexpr uint8_t BOOK_ACTIVITY_NESTING = 3;  // days[] items
constexpr uint8_t DEVICE_STATS_NESTING = 6;   // devices[] items hold stats, whose daily[] holds objects
constexpr uint8_t DEVICE_BOOKS_NESTING = 6;   // items[] hold stats, whose daily[] holds objects
constexpr uint8_t PROGRESS_NESTING = 5;       // items[] hold lists (genres), one level spare for objects in them

constexpr int16_t MIN_UTC_OFFSET = -720;
constexpr int16_t MAX_UTC_OFFSET = 840;

using Outcome = StatsSyncClient::Outcome;
using Endpoint = StatsSyncClient::Endpoint;

// Gives ArduinoJson at most budget bytes in all. A refused request makes the parse fail with
// NoMemory, so SyncRequest::exchange returns 0 and the fetch TRANSIENT. Each block keeps its size
// in a header so deallocate can return it to the budget.
class BudgetAllocator : public ArduinoJson::Allocator {
 public:
  explicit BudgetAllocator(const size_t budget) : left(budget) {}
  BudgetAllocator(const BudgetAllocator&) = delete;
  BudgetAllocator& operator=(const BudgetAllocator&) = delete;

  void* allocate(const size_t size) override {
    if (size > left) return nullptr;
    auto* block = static_cast<unsigned char*>(malloc(HEADER + size));
    if (!block) return nullptr;
    memcpy(block, &size, sizeof(size));
    left -= size;
    return block + HEADER;
  }

  void deallocate(void* pointer) override {
    if (!pointer) return;
    unsigned char* block = static_cast<unsigned char*>(pointer) - HEADER;
    size_t size;
    memcpy(&size, block, sizeof(size));
    left += size;
    free(block);
  }

  void* reallocate(void* pointer, const size_t size) override {
    if (!pointer) return allocate(size);
    unsigned char* block = static_cast<unsigned char*>(pointer) - HEADER;
    size_t old;
    memcpy(&old, block, sizeof(old));
    if (size > old && size - old > left) return nullptr;
    auto* moved = static_cast<unsigned char*>(realloc(block, HEADER + size));
    if (!moved) return nullptr;
    memcpy(moved, &size, sizeof(size));
    left = left + old - size;
    return moved + HEADER;
  }

 private:
  static constexpr size_t HEADER = alignof(std::max_align_t);
  size_t left;
};

template <typename T>
void clear(T& out) {
  memset(&out, 0, sizeof(out));
}

uint32_t count(const JsonVariantConst value) { return value.is<uint32_t>() ? value.as<uint32_t>() : 0; }

// A JSON fraction 0..1 as basis points; anything else reads as 0.
uint16_t basisPoints(const JsonVariantConst value) {
  if (!value.is<double>()) return 0;
  const double fraction = value.as<double>();
  if (!(fraction > 0)) return 0;
  if (fraction >= 1) return StatsMath::PROGRESS_FULL_BP;
  return static_cast<uint16_t>(std::lround(fraction * StatsMath::PROGRESS_FULL_BP));
}

// Copies a JSON string into a fixed buffer, cut to fit at a UTF-8 character boundary.
void copyText(char* out, const size_t size, const JsonVariantConst value) {
  out[0] = '\0';
  const char* text = value.as<const char*>();
  if (!text) return;
  size_t length = strnlen(text, size);
  if (length >= size) length = static_cast<size_t>(utf8SafeTruncateBuffer(text, static_cast<int>(size - 1)));
  memcpy(out, text, length);
  out[length] = '\0';
}

// copyText for book metadata a reader sees: a cut text ends with "…".
template <size_t N>
void copyMetadata(char (&out)[N], const JsonVariantConst value) {
  constexpr char ELLIPSIS[] = "\xE2\x80\xA6";
  static_assert(N > sizeof(ELLIPSIS));
  const char* text = value.as<const char*>();
  if (!text || strnlen(text, N) < N) {
    copyText(out, N, value);
    return;
  }
  copyText(out, N - (sizeof(ELLIPSIS) - 1), value);
  strcat(out, ELLIPSIS);
}

bool isDocumentChar(const char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

// docs/API.md "Document identity". "." and ".." are refused too: in a URL path they would name
// another route.
bool validDocument(const char* document) {
  if (!document) return false;
  const size_t length = strnlen(document, DOCUMENT_SIZE);
  if (length == 0 || length >= DOCUMENT_SIZE) return false;
  if (strcmp(document, ".") == 0 || strcmp(document, "..") == 0) return false;
  for (size_t i = 0; i < length; ++i) {
    if (!isDocumentChar(document[i])) return false;
  }
  return true;
}

int8_t base64Value(const char c) {
  if (c >= 'A' && c <= 'Z') return static_cast<int8_t>(c - 'A');
  if (c >= 'a' && c <= 'z') return static_cast<int8_t>(c - 'a' + 26);
  if (c >= '0' && c <= '9') return static_cast<int8_t>(c - '0' + 52);
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

// Standard padded base64. Checks the whole text and writes at most size bytes: the first bytes
// hold the newest days, so a longer bitmap keeps its newest part. Returns the bytes written, or
// -1 when text is not valid base64.
int decodeBase64(const char* text, uint8_t* out, const size_t size) {
  if (!text) return -1;
  const size_t length = strlen(text);
  if (length % 4 != 0) return -1;
  size_t written = 0;
  for (size_t at = 0; at < length; at += 4) {
    const bool last = at + 4 == length;
    const int8_t a = base64Value(text[at]);
    const int8_t b = base64Value(text[at + 1]);
    const bool pad3 = last && text[at + 2] == '=';
    const bool pad4 = last && text[at + 3] == '=';
    const int8_t c = pad3 ? 0 : base64Value(text[at + 2]);
    const int8_t d = pad4 ? 0 : base64Value(text[at + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0 || (pad3 && !pad4)) return -1;
    const uint32_t v = uint32_t(a) << 18 | uint32_t(b) << 12 | uint32_t(c) << 6 | uint32_t(d);
    const uint8_t bytes[3] = {static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
    const size_t produced = pad3 ? 1 : pad4 ? 2 : 3;
    for (size_t i = 0; i < produced && written < size; ++i) out[written++] = bytes[i];
  }
  return static_cast<int>(written);
}

// Days since 1970-01-01 of a Gregorian date (H. Hinnant, days_from_civil).
int32_t daysFromCivil(int32_t year, const uint32_t month, const uint32_t day) {
  year -= month <= 2;
  const int32_t era = year / 400;
  const uint32_t yearOfEra = static_cast<uint32_t>(year - era * 400);
  const uint32_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
  const uint32_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int32_t>(dayOfEra) - 719468;
}

// "YYYY-MM-DD" from 2000-01-01 to 2099-12-31 as days since 2000-01-01, else NO_DAY.
int32_t parseDay(const char* text) {
  if (!text || strlen(text) != 10 || text[4] != '-' || text[7] != '-') return StatsMath::NO_DAY;
  uint32_t parts[3] = {};
  const uint8_t starts[3] = {0, 5, 8};
  const uint8_t lengths[3] = {4, 2, 2};
  for (size_t p = 0; p < 3; ++p) {
    for (size_t i = 0; i < lengths[p]; ++i) {
      const char c = text[starts[p] + i];
      if (c < '0' || c > '9') return StatsMath::NO_DAY;
      parts[p] = parts[p] * 10 + static_cast<uint32_t>(c - '0');
    }
  }
  const uint32_t year = parts[0];
  const uint32_t month = parts[1];
  const uint32_t day = parts[2];
  if (year < 2000 || year > 2099 || month < 1 || month > 12 || day < 1) return StatsMath::NO_DAY;
  static const uint8_t DAYS_IN_MONTH[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = year % 4 == 0;  // exact for 2000..2099
  if (day > DAYS_IN_MONTH[month - 1] + (month == 2 && leap ? 1u : 0u)) return StatsMath::NO_DAY;
  return daysFromCivil(static_cast<int32_t>(year), month, day) - daysFromCivil(2000, 1, 1);
}

std::string query(const char* path, const int16_t utcOffsetMinutes) {
  int16_t offset = utcOffsetMinutes;
  if (offset < MIN_UTC_OFFSET) offset = MIN_UTC_OFFSET;
  if (offset > MAX_UTC_OFFSET) offset = MAX_UTC_OFFSET;
  char tz[16];
  snprintf(tz, sizeof(tz), "?tz=%d", -offset);
  return std::string(path) + tz;
}

void addBookFields(JsonObject filter) {
  filter["document"] = true;
  filter["started_at"] = true;
  filter["last_at"] = true;
  filter["percentage"] = true;
  filter["finished_at"] = true;
  filter["page_count"] = true;
  filter["pages_read"] = true;
  filter["days_to_finish"] = true;
}

// False when the entry has no valid document.
bool readBook(const JsonObjectConst in, ActivityBook& out) {
  const char* document = in["document"].as<const char*>();
  if (!validDocument(document)) return false;
  memset(&out, 0, sizeof(out));  // no stale bytes after the document's terminator
  strcpy(out.document, document);
  out.startedAt = count(in["started_at"]);
  out.lastAt = count(in["last_at"]);
  out.finishedAt = count(in["finished_at"]);
  out.percentageBp = basisPoints(in["percentage"]);
  out.pageCount = count(in["page_count"]);
  out.pagesRead = count(in["pages_read"]);
  const JsonVariantConst daysToFinish = in["days_to_finish"];
  out.daysToFinish =
      daysToFinish.is<uint32_t>() && daysToFinish.as<uint32_t>() <= INT32_MAX ? daysToFinish.as<int32_t>() : -1;
  return true;
}

// Percent-encodes every byte but the URL unreserved characters (RFC 3986).
std::string urlEncode(const char* text) {
  static const char HEX_DIGITS[] = "0123456789ABCDEF";
  std::string out;
  for (const char* p = text; *p; ++p) {
    const auto c = static_cast<unsigned char>(*p);
    if (isDocumentChar(static_cast<char>(c)) || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += HEX_DIGITS[c >> 4];
      out += HEX_DIGITS[c & 0xf];
    }
  }
  return out;
}

// Steps through JSON text that ArduinoJson has already accepted, without heap. Every read stays before
// end, and text it does not expect ends the walk.
struct JsonText {
  const char* at;
  const char* end;

  void space() {
    while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r')) ++at;
  }
  bool take(const char c) {
    space();
    if (at == end || *at != c) return false;
    ++at;
    return true;
  }
  // A string without its quotes, escapes as they are.
  bool string(std::string_view& out) {
    if (!take('"')) return false;
    const char* const start = at;
    for (; at < end; ++at) {
      if (*at == '\\') {
        ++at;
      } else if (*at == '"') {
        out = std::string_view(start, at - start);
        ++at;
        return true;
      }
    }
    at = end;
    return false;
  }
  // Moves past one value of any type.
  bool skip() {
    space();
    std::string_view ignored;
    size_t depth = 0;
    do {
      if (at == end) return false;
      if (*at == '"') {
        if (!string(ignored)) return false;
      } else if (*at == '{' || *at == '[') {
        ++depth;
        ++at;
      } else if (*at == '}' || *at == ']') {
        if (depth == 0) return false;
        --depth;
        ++at;
      } else if (depth > 0) {
        ++at;
      } else {
        const char* const start = at;
        while (at < end && !strchr(",]} \t\r\n", *at)) ++at;
        return at != start;
      }
    } while (depth > 0);
    return true;
  }
  // The next key of the object being read, with at on its value. False at the object's end.
  bool member(std::string_view& key) {
    if (take('}')) return false;
    take(',');
    return string(key) && take(':');
  }
  // Moves to the value of this key in the object being read.
  bool find(const std::string_view wanted) {
    std::string_view key;
    while (member(key)) {
      if (key == wanted) return true;
      if (!skip()) return false;
    }
    return false;
  }
  // Moves to the next value of the array being read. False at the array's end.
  bool element() {
    if (take(']')) return false;
    take(',');
    space();
    return at < end;
  }
};

// The text of a number as count() reads it: 0 unless it is a whole number that fits.
uint32_t wholeNumber(const std::string_view text) {
  if (text.empty() || text.size() > 10) return 0;
  uint64_t value = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') return 0;
    value = value * 10 + static_cast<uint64_t>(c - '0');
  }
  return value <= UINT32_MAX ? static_cast<uint32_t>(value) : 0;
}

// Drops the entries at least this many days before the newest day.
void dropDays(DeviceDays& out, const int32_t ago) {
  uint16_t kept = 0;
  for (uint16_t i = 0; i < out.count; ++i) {
    if (out.days[i].ago < ago) out.days[kept++] = out.days[i];
  }
  out.count = kept;
}

void addDeviceDay(DeviceDays& out, const uint8_t book, const int32_t day, const uint32_t seconds) {
  constexpr auto WINDOW = static_cast<int32_t>(MAX_DEVICE_BOOK_DAYS);
  if (seconds == 0 || day == StatsMath::NO_DAY || (out.cutDay != StatsMath::NO_DAY && day <= out.cutDay)) return;
  if (out.newestDay == StatsMath::NO_DAY) out.newestDay = day;
  if (out.newestDay - day >= WINDOW) return;
  if (day > out.newestDay) {
    const int32_t moved = day - out.newestDay;
    dropDays(out, WINDOW - moved);
    for (uint16_t i = 0; i < out.count; ++i) out.days[i].ago = static_cast<uint8_t>(out.days[i].ago + moved);
    out.newestDay = day;
  }
  const auto ago = static_cast<uint8_t>(out.newestDay - day);
  const auto kept = static_cast<uint16_t>(seconds < UINT16_MAX ? seconds : UINT16_MAX);
  uint8_t oldest = 0;
  for (uint16_t i = 0; i < out.count; ++i) {
    DeviceDay& entry = out.days[i];
    if (entry.book == book && entry.ago == ago) {
      if (kept > entry.seconds) entry.seconds = kept;  // the server keeps the larger value of a day sent twice
      return;
    }
    if (entry.ago > oldest) oldest = entry.ago;
  }
  if (out.count == MAX_DEVICE_DAYS) {
    // A day goes whole, so the days after cutDay stay whole. One day holds at most MAX_DEVICE_BOOKS
    // entries, so a full list always has an older day to drop.
    static_assert(MAX_DEVICE_DAYS > MAX_DEVICE_BOOKS);
    if (ago <= oldest) dropDays(out, oldest);
    out.cutDay = out.newestDay - (ago > oldest ? ago : oldest);
    if (ago >= oldest) return;
  }
  out.days[out.count++] = DeviceDay{book, ago, kept};
}

// Walks items[] of a /stats/books body for each item's stats.daily, which the filter leaves out: a page
// may hold about 900 days, more than DEVICE_BOOKS_MAX_HEAP once parsed.
class DailyLists {
 public:
  explicit DailyLists(const char* body) : items{body, body + SyncRequest::BUFFER_SIZE} {
    if (!items.take('{') || !items.find("items") || !items.take('[')) items.at = items.end;
  }

  // Moves to the next item. Its list is then what add() reads.
  void next() {
    list = {items.end, items.end};
    if (!items.element()) {
      items.at = items.end;
      return;
    }
    JsonText item = items;
    if (!items.skip()) items.at = items.end;
    if (item.take('{') && item.find("stats") && item.take('{') && item.find("daily") && item.take('[')) list = item;
  }

  void add(const uint8_t book, const int32_t today, DeviceDays& out) {
    while (list.element()) {
      if (!list.take('{')) {
        if (!list.skip()) return;
        continue;
      }
      char date[11] = {};
      uint32_t seconds = 0;
      std::string_view key;
      while (list.member(key)) {
        list.space();
        const char* const start = list.at;
        if (!list.skip()) return;
        const std::string_view value(start, list.at - start);
        if (key == "date" && value.size() == sizeof(date) + 1 && value[0] == '"') {
          memcpy(date, value.data() + 1, sizeof(date) - 1);
        } else if (key == "seconds") {
          seconds = wholeNumber(value);
        }
      }
      const int32_t day = parseDay(date);
      if (today == StatsMath::NO_DAY || day <= today + 1) addDeviceDay(out, book, day, seconds);
    }
  }

 private:
  JsonText items;
  JsonText list{nullptr, nullptr};
};

Outcome finish(const Outcome outcome, const bool parsed, [[maybe_unused]] const char* endpoint) {
  if (outcome != Outcome::OK) return outcome;
  if (parsed) return Outcome::OK;
  LOG_ERR("RSS", "Stats %s answer lacks required fields", endpoint);
  return Outcome::TRANSIENT;
}
}  // namespace

Outcome fetchSummary(StatsSyncClient& client, Summary& out) {
  clear(out);
  out.anchorDay = StatsMath::NO_DAY;
  JsonDocument filter;
  for (const char* key : {"sessions", "seconds", "pages", "completed", "tod", "dow", "anchor_day", "history_b64",
                          "streak", "current_streak"}) {
    filter[key] = true;
  }
  JsonObject device = filter["devices"].add<JsonObject>();
  device["device_id"] = true;
  device["device"] = true;
  device["updated_at"] = true;
  BudgetAllocator heap(SUMMARY_MAX_HEAP);
  JsonDocument doc(&heap);
  const Outcome outcome =
      client.get(Endpoint::SUMMARY, "/api/v1/stats/summary", doc, filter, SUMMARY_NESTING, SUMMARY_MAX_BODY);
  const bool parsed = doc["sessions"].is<uint32_t>() && doc["seconds"].is<uint32_t>();
  if (outcome == Outcome::OK && parsed) {
    out.sessions = count(doc["sessions"]);
    out.seconds = count(doc["seconds"]);
    out.pages = count(doc["pages"]);
    out.serverCompleted = count(doc["completed"]);
    for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; ++i) out.tod[i] = count(doc["tod"][i]);
    for (size_t i = 0; i < 7; ++i) out.dow[i] = count(doc["dow"][i]);
    if (doc["anchor_day"].is<uint32_t>() && doc["anchor_day"].as<uint32_t>() <= INT32_MAX) {
      out.anchorDay = doc["anchor_day"].as<int32_t>();
      out.hasHistory = decodeBase64(doc["history_b64"].as<const char*>(), out.history, sizeof(out.history)) > 0;
      if (!out.hasHistory) memset(out.history, 0, sizeof(out.history));
    }
    out.streak = count(doc["streak"]);
    out.currentStreak = count(doc["current_streak"]);
    for (const JsonObjectConst entry : doc["devices"].as<JsonArrayConst>()) {
      if (entry.isNull()) continue;
      if (out.devicesTotal < UINT16_MAX) ++out.devicesTotal;
      if (out.deviceCount == MAX_DEVICES) continue;
      Device& kept = out.devices[out.deviceCount++];
      copyText(kept.id, sizeof(kept.id), entry["device_id"]);
      copyText(kept.name, sizeof(kept.name), entry["device"]);
      kept.updatedAt = count(entry["updated_at"]);
    }
  }
  return finish(outcome, parsed, "summary");
}

Outcome fetchOverview(StatsSyncClient& client, const int16_t utcOffsetMinutes, const uint16_t days, Overview& out) {
  clear(out);
  out.anchorDay = StatsMath::NO_DAY;
  const uint16_t asked = days < 1 ? 1 : days > MAX_OVERVIEW_DAYS ? MAX_OVERVIEW_DAYS : days;
  JsonDocument filter;
  for (const char* key : {"anchor_day", "days", "history_b64", "reading_days", "current_streak", "longest_streak",
                          "books_finished", "finished_this_year", "pages_read", "page_counts_pending", "seconds",
                          "sessions", "today_seconds", "week_seconds"}) {
    filter[key] = true;
  }
  char daysParam[16];
  snprintf(daysParam, sizeof(daysParam), "&days=%u", static_cast<unsigned>(asked));
  BudgetAllocator heap(OVERVIEW_MAX_HEAP);
  JsonDocument doc(&heap);
  const Outcome outcome = client.get(Endpoint::OVERVIEW, query("/api/v1/stats/overview", utcOffsetMinutes) + daysParam,
                                     doc, filter, OVERVIEW_NESTING, OVERVIEW_MAX_BODY);
  const bool parsed = doc["anchor_day"].is<uint32_t>() && doc["anchor_day"].as<uint32_t>() <= INT32_MAX &&
                      doc["reading_days"].is<uint32_t>();
  if (outcome == Outcome::OK && parsed) {
    out.anchorDay = doc["anchor_day"].as<int32_t>();
    const uint32_t answered = count(doc["days"]);
    out.days = answered > 0 && answered < asked ? static_cast<uint16_t>(answered) : asked;
    const int decoded = decodeBase64(doc["history_b64"].as<const char*>(), out.history, (out.days + 7) / 8);
    out.historyBytes = decoded > 0 ? static_cast<uint16_t>(decoded) : 0;
    if (decoded <= 0) memset(out.history, 0, sizeof(out.history));
    out.readingDays = count(doc["reading_days"]);
    out.currentStreak = count(doc["current_streak"]);
    out.longestStreak = count(doc["longest_streak"]);
    out.serverBooksFinished = count(doc["books_finished"]);
    out.serverFinishedThisYear = count(doc["finished_this_year"]);
    out.pagesRead = count(doc["pages_read"]);
    out.pageCountsPending = count(doc["page_counts_pending"]);
    out.seconds = count(doc["seconds"]);
    out.sessions = count(doc["sessions"]);
    out.todaySeconds = count(doc["today_seconds"]);
    out.weekSeconds = count(doc["week_seconds"]);
  }
  return finish(outcome, parsed, "overview");
}

Outcome fetchActivity(StatsSyncClient& client, const int16_t utcOffsetMinutes, Activity& out) {
  clear(out);
  JsonDocument filter;
  filter["pages_total"] = true;
  filter["page_counts_pending"] = true;
  addBookFields(filter["books"].add<JsonObject>());
  BudgetAllocator heap(ACTIVITY_MAX_HEAP);
  JsonDocument doc(&heap);
  const Outcome outcome = client.get(Endpoint::ACTIVITY, query("/api/v1/stats/activity", utcOffsetMinutes), doc, filter,
                                     ACTIVITY_NESTING, ACTIVITY_MAX_BODY);
  const bool parsed = doc["books"].is<JsonArrayConst>();
  if (outcome == Outcome::OK && parsed) {
    out.pagesTotal = count(doc["pages_total"]);
    out.pageCountsPending = count(doc["page_counts_pending"]);
    ActivityBook book{};
    for (const JsonObjectConst entry : doc["books"].as<JsonArrayConst>()) {
      if (entry.isNull() || !readBook(entry, book)) continue;
      if (out.booksTotal < UINT16_MAX) ++out.booksTotal;
      if (out.bookCount < MAX_ACTIVITY_BOOKS) out.books[out.bookCount++] = book;
    }
  }
  return finish(outcome, parsed, "activity");
}

Outcome fetchBookActivity(StatsSyncClient& client, const char* document, const int16_t utcOffsetMinutes,
                          BookActivity& out) {
  clear(out);
  out.book.daysToFinish = -1;
  if (!validDocument(document)) {
    LOG_ERR("RSS", "Invalid stats document key");
    return Outcome::TRANSIENT;
  }
  JsonDocument filter;
  addBookFields(filter.to<JsonObject>());
  filter["completed"] = true;
  filter["start_manual"] = true;
  filter["finish_manual"] = true;
  JsonObject day = filter["days"].add<JsonObject>();
  for (const char* key : {"day", "syncs", "pages", "seconds", "from", "to"}) day[key] = true;
  const std::string path = std::string("/api/v1/stats/books/") + document + "/activity";
  BudgetAllocator heap(BOOK_ACTIVITY_MAX_HEAP);
  JsonDocument doc(&heap);
  const Outcome outcome = client.get(Endpoint::BOOK_ACTIVITY, query(path.c_str(), utcOffsetMinutes), doc, filter,
                                     BOOK_ACTIVITY_NESTING, BOOK_ACTIVITY_MAX_BODY);
  const bool parsed = doc.is<JsonObjectConst>() && readBook(doc.as<JsonObjectConst>(), out.book);
  if (outcome == Outcome::OK && parsed) {
    out.completed = doc["completed"] | false;
    out.startManual = doc["start_manual"] | false;
    out.finishManual = doc["finish_manual"] | false;
    for (const JsonObjectConst entry : doc["days"].as<JsonArrayConst>()) {
      if (entry.isNull()) continue;
      const int32_t dayNumber = parseDay(entry["day"].as<const char*>());
      if (dayNumber == StatsMath::NO_DAY) continue;
      const uint32_t seconds = count(entry["seconds"]);
      out.totalSeconds = seconds > UINT32_MAX - out.totalSeconds ? UINT32_MAX : out.totalSeconds + seconds;
      if (out.daysTotal < UINT16_MAX) ++out.daysTotal;
      if (out.dayCount == MAX_BOOK_DAYS) continue;
      BookDay& kept = out.days[out.dayCount++];
      kept.day = dayNumber;
      kept.syncs = count(entry["syncs"]);
      kept.pages = count(entry["pages"]);
      kept.seconds = seconds;
      kept.fromBp = basisPoints(entry["from"]);
      kept.toBp = basisPoints(entry["to"]);
    }
  }
  return finish(outcome, parsed, "book activity");
}

Outcome fetchDeviceStats(StatsSyncClient& client, const char* deviceId, const uint32_t since, DeviceStats& out) {
  clear(out);
  out.lastDay = StatsMath::NO_DAY;
  const size_t idLength = deviceId ? strnlen(deviceId, DEVICE_ID_SIZE) : 0;
  if (idLength == 0 || idLength >= DEVICE_ID_SIZE) {
    LOG_ERR("RSS", "Invalid stats device id");
    return Outcome::TRANSIENT;
  }
  JsonDocument filter;
  JsonObject device = filter["devices"].add<JsonObject>();
  device["device_id"] = true;
  device["device"] = true;
  device["updated_at"] = true;
  JsonObject stats = device["stats"].to<JsonObject>();
  for (const char* key : {"sessions", "seconds", "pages", "completed", "tod", "dow"}) stats[key] = true;
  JsonObject day = stats["daily"].add<JsonObject>();
  day["date"] = true;
  day["seconds"] = true;
  std::string path = "/api/v1/stats/global?device_id=" + urlEncode(deviceId);
  if (since > 0) path += "&since=" + std::to_string(since);
  BudgetAllocator heap(DEVICE_STATS_MAX_HEAP);
  JsonDocument doc(&heap);
  // BOOK_ACTIVITY's mapping: a 404 means "not known" and marks nothing, so a server without this
  // route never stops the other stats GETs.
  const Outcome outcome =
      client.get(Endpoint::BOOK_ACTIVITY, path, doc, filter, DEVICE_STATS_NESTING, DEVICE_STATS_MAX_BODY);
  if (outcome != Outcome::OK) return outcome;
  if (!doc["devices"].is<JsonArrayConst>()) return finish(outcome, false, "device");
  JsonObjectConst entry;
  for (const JsonObjectConst candidate : doc["devices"].as<JsonArrayConst>()) {
    const char* id = candidate["device_id"].as<const char*>();
    if (id && strcmp(id, deviceId) == 0) {
      entry = candidate;
      break;
    }
  }
  if (entry.isNull()) {
    LOG_INF("RSS", "Stats device has no snapshot");
    return Outcome::NOT_FOUND;
  }
  const JsonObjectConst in = entry["stats"];
  if (!in["sessions"].is<uint32_t>() || !in["seconds"].is<uint32_t>()) return finish(outcome, false, "device");
  copyText(out.device.id, sizeof(out.device.id), entry["device_id"]);
  copyText(out.device.name, sizeof(out.device.name), entry["device"]);
  out.device.updatedAt = count(entry["updated_at"]);
  out.sessions = count(in["sessions"]);
  out.seconds = count(in["seconds"]);
  out.pages = count(in["pages"]);
  out.serverCompleted = count(in["completed"]);
  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; ++i) out.tod[i] = count(in["tod"][i]);
  for (size_t i = 0; i < 7; ++i) out.dow[i] = count(in["dow"][i]);
  const JsonArrayConst daily = in["daily"].as<JsonArrayConst>();
  for (const JsonObjectConst item : daily) {
    const int32_t dayNumber = parseDay(item["date"].as<const char*>());
    if (dayNumber != StatsMath::NO_DAY && (out.lastDay == StatsMath::NO_DAY || dayNumber > out.lastDay)) {
      out.lastDay = dayNumber;
    }
  }
  for (const JsonObjectConst item : daily) {
    const int32_t dayNumber = parseDay(item["date"].as<const char*>());
    if (dayNumber == StatsMath::NO_DAY || out.lastDay - dayNumber >= static_cast<int32_t>(DEVICE_DAYS)) continue;
    uint32_t& kept = out.daySeconds[out.lastDay - dayNumber];
    const uint32_t seconds = count(item["seconds"]);
    if (seconds > kept) kept = seconds;  // the server keeps the larger value of a day sent twice
  }
  return Outcome::OK;
}

Outcome fetchProgressTitles(StatsSyncClient& client, char (&cursor)[CURSOR_SIZE], BookTitle* wanted, const size_t count,
                            uint32_t& pending) {
  JsonDocument filter;
  filter["next"] = true;
  JsonObject item = filter["items"].add<JsonObject>();
  for (const char* key : {"document", "title", "author"}) item[key] = true;
  std::string path = "/api/v1/progress?limit=" + std::to_string(PROGRESS_TITLES_LIMIT);
  if (cursor[0] != '\0') path += "&cursor=" + urlEncode(cursor);
  BudgetAllocator heap(PROGRESS_TITLES_MAX_HEAP);
  JsonDocument doc(&heap);
  // BOOK_ACTIVITY's mapping, as for fetchDeviceStats: a 404 marks nothing.
  const Outcome outcome =
      client.get(Endpoint::BOOK_ACTIVITY, path, doc, filter, PROGRESS_NESTING, PROGRESS_TITLES_MAX_BODY);
  if (outcome != Outcome::OK) return outcome;
  if (!doc["items"].is<JsonArrayConst>()) return finish(outcome, false, "progress");
  for (const JsonObjectConst entry : doc["items"].as<JsonArrayConst>()) {
    const char* document = entry["document"].as<const char*>();
    if (!validDocument(document)) continue;
    for (size_t i = 0; i < count; ++i) {
      const uint32_t bit = uint32_t{1} << i;
      if (!(pending & bit) || strcasecmp(wanted[i].document, document) != 0) continue;
      copyMetadata(wanted[i].title, entry["title"]);
      copyMetadata(wanted[i].author, entry["author"]);
      pending &= ~bit;
    }
  }
  const char* next = doc["next"].as<const char*>();
  if (next && strnlen(next, CURSOR_SIZE) >= CURSOR_SIZE) {
    LOG_ERR("RSS", "Progress cursor too long");
    return Outcome::TRANSIENT;
  }
  strcpy(cursor, next ? next : "");
  return Outcome::OK;
}

void clearDeviceDays(DeviceDays& out, const char* deviceId) {
  clear(out);
  strcpy(out.deviceId, deviceId);
  out.newestDay = StatsMath::NO_DAY;
  out.cutDay = StatsMath::NO_DAY;
}

Outcome fetchDeviceBooks(StatsSyncClient& client, const char* cursor, DeviceBooks& out, char (&next)[CURSOR_SIZE],
                         DeviceDays* days, const int32_t today) {
  next[0] = '\0';
  if (!cursor) cursor = "";
  const size_t idLength = strnlen(out.deviceId, DEVICE_ID_SIZE);
  if (idLength == 0 || idLength >= DEVICE_ID_SIZE || strnlen(cursor, CURSOR_SIZE) >= CURSOR_SIZE) {
    LOG_ERR("RSS", "Invalid stats device id or cursor");
    return Outcome::TRANSIENT;
  }
  JsonDocument filter;
  filter["next"] = true;
  JsonObject item = filter["items"].add<JsonObject>();
  item["device_id"] = true;
  item["document"] = true;
  item["title"] = true;
  item["author"] = true;
  JsonObject stats = item["stats"].to<JsonObject>();
  for (const char* key : {"sessions", "seconds", "pages"}) stats[key] = true;
  std::string path =
      "/api/v1/stats/books?device_id=" + urlEncode(out.deviceId) + "&limit=" + std::to_string(DEVICE_BOOKS_PAGE);
  if (cursor[0] != '\0') path += "&cursor=" + urlEncode(cursor);
  BudgetAllocator heap(DEVICE_BOOKS_MAX_HEAP);
  JsonDocument doc(&heap);
  // BOOK_ACTIVITY's mapping, as for fetchDeviceStats: a 404 marks nothing.
  const Outcome outcome =
      client.get(Endpoint::BOOK_ACTIVITY, path, doc, filter, DEVICE_BOOKS_NESTING, DEVICE_BOOKS_MAX_BODY);
  if (outcome != Outcome::OK) return outcome;
  if (!doc["items"].is<JsonArrayConst>()) return finish(outcome, false, "device books");
  DailyLists daily(client.body());
  for (const JsonObjectConst entry : doc["items"].as<JsonArrayConst>()) {
    daily.next();  // every item counts, also the skipped ones
    const char* id = entry["device_id"].as<const char*>();
    if (!id || strcmp(id, out.deviceId) != 0) continue;
    const char* document = entry["document"].as<const char*>();
    const JsonObjectConst in = entry["stats"];
    if (!validDocument(document) || !in["sessions"].is<uint32_t>() || !in["seconds"].is<uint32_t>()) {
      return finish(outcome, false, "device books");
    }
    bool known = false;
    for (size_t i = 0; i < out.count; ++i) {
      if (strcasecmp(out.books[i].document, document) == 0) known = true;
    }
    if (known) continue;
    if (out.count == MAX_DEVICE_BOOKS) {
      out.cut = true;
      continue;
    }
    if (days) daily.add(out.count, today, *days);
    DeviceBook& book = out.books[out.count++];
    memset(&book, 0, sizeof(book));
    strcpy(book.document, document);
    copyMetadata(book.title, entry["title"]);
    copyMetadata(book.author, entry["author"]);
    book.sessions = count(in["sessions"]);
    book.seconds = count(in["seconds"]);
    book.pages = count(in["pages"]);
  }
  if (doc["next"].is<const char*>()) {
    const char* text = doc["next"].as<const char*>();
    if (strnlen(text, CURSOR_SIZE) >= CURSOR_SIZE) {
      LOG_ERR("RSS", "Stats books cursor too long");
      return Outcome::TRANSIENT;
    }
    strcpy(next, text);
  }
  return Outcome::OK;
}

}  // namespace statsParsers

#endif
