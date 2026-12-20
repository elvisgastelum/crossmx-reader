#if CROSSMX_READING_STATS

#include "StatsMath.h"

#include <algorithm>
#include <cstring>
#include <ctime>

namespace StatsMath {
namespace {

constexpr int64_t SECONDS_PER_DAY = 86400;
constexpr int64_t SECONDS_PER_HOUR = 3600;
// 2000-01-01 00:00:00 UTC, day 0.
constexpr int64_t EPOCH_2000 = SessionLogReader::MIN_DATED_START;

int64_t floorDiv(const int64_t a, const int64_t b) {
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
  return q;
}

int64_t floorMod(const int64_t a, const int64_t b) { return a - floorDiv(a, b) * b; }

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseDoc(const char* doc, uint8_t out[16]) {
  for (size_t i = 0; i < 16; i++) {
    const int hi = hexValue(doc[i * 2]);
    if (hi < 0) return false;
    const int lo = hexValue(doc[i * 2 + 1]);
    if (lo < 0) return false;
    out[i] = static_cast<uint8_t>(hi << 4 | lo);
  }
  return true;
}

size_t ringBit(const int32_t day) { return static_cast<size_t>(day % static_cast<int32_t>(HISTORY_DAYS)); }

}  // namespace

int32_t localDay(const int64_t unixSeconds, const int16_t utcOffsetMinutes) {
  if (unixSeconds < SessionLogReader::MIN_DATED_START || unixSeconds >= MAX_DATED_START) return NO_DAY;
  const int64_t local = unixSeconds + int64_t{utcOffsetMinutes} * 60;
  const int64_t day = floorDiv(local - EPOCH_2000, SECONDS_PER_DAY);
  if (day < 0) return NO_DAY;
  return static_cast<int32_t>(day);
}

uint8_t localHour(const int64_t unixSeconds, const int16_t utcOffsetMinutes) {
  const int64_t local = unixSeconds + int64_t{utcOffsetMinutes} * 60;
  return static_cast<uint8_t>(floorMod(local, SECONDS_PER_DAY) / SECONDS_PER_HOUR);
}

int16_t utcOffsetMinutesAt(const int64_t unixSeconds) {
  const time_t at = static_cast<time_t>(unixSeconds);
  struct tm local;
  struct tm utc;
  localtime_r(&at, &local);
  gmtime_r(&at, &utc);
  // Reading the UTC fields as local time shifts the result by exactly the zone offset.
  utc.tm_isdst = local.tm_isdst;
  return static_cast<int16_t>(std::clamp(static_cast<int>((at - mktime(&utc)) / 60), -720, 840));
}

int32_t today(const bool hasClockChip, const int64_t nowUnixSeconds) {
  if (!hasClockChip) return NO_DAY;
  return today(nowUnixSeconds);
}

int32_t today(const int64_t knownNow) {
  if (knownNow <= 0) return NO_DAY;
  return localDay(knownNow, utcOffsetMinutesAt(knownNow));
}

TimeOfDay timeOfDay(const uint8_t hour) {
  if (hour < 6) return NIGHT;
  if (hour < 12) return MORNING;
  if (hour < 18) return AFTERNOON;
  return EVENING;
}

uint8_t weekday(const int32_t day) { return static_cast<uint8_t>(floorMod(int64_t{day} + 5, 7)); }

bool encodeBase64(const uint8_t* data, const size_t size, char* out, const size_t outSize) {
  static const char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const size_t needed = 4 * ((size + 2) / 3) + 1;
  if (outSize < needed) {
    if (outSize > 0) out[0] = '\0';
    return false;
  }
  size_t o = 0;
  size_t i = 0;
  for (; i + 3 <= size; i += 3) {
    const uint32_t v = uint32_t{data[i]} << 16 | uint32_t{data[i + 1]} << 8 | data[i + 2];
    out[o++] = ALPHABET[v >> 18 & 63];
    out[o++] = ALPHABET[v >> 12 & 63];
    out[o++] = ALPHABET[v >> 6 & 63];
    out[o++] = ALPHABET[v & 63];
  }
  const size_t rest = size - i;
  if (rest == 1) {
    const uint32_t v = uint32_t{data[i]} << 16;
    out[o++] = ALPHABET[v >> 18 & 63];
    out[o++] = ALPHABET[v >> 12 & 63];
    out[o++] = '=';
    out[o++] = '=';
  } else if (rest == 2) {
    const uint32_t v = uint32_t{data[i]} << 16 | uint32_t{data[i + 1]} << 8;
    out[o++] = ALPHABET[v >> 18 & 63];
    out[o++] = ALPHABET[v >> 12 & 63];
    out[o++] = ALPHABET[v >> 6 & 63];
    out[o++] = '=';
  }
  out[o] = '\0';
  return true;
}

Accumulator::Accumulator(const bool hasClockChip, const int32_t today)
    : hasClockChip_(hasClockChip), today_(today), historyTop_(today) {}

bool Accumulator::markFinished(const char* doc) {
  uint8_t key[16];
  if (!parseDoc(doc, key)) return false;
  size_t lo = 0;
  size_t hi = finishedCount_;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    const int cmp = std::memcmp(finished_[mid], key, sizeof(key));
    if (cmp == 0) return false;
    if (cmp < 0) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  totals_.booksFinished++;
  if (finishedCount_ < MAX_FINISHED_BOOKS) {
    std::memmove(finished_[lo + 1], finished_[lo], (finishedCount_ - lo) * sizeof(finished_[0]));
    std::memcpy(finished_[lo], key, sizeof(key));
    finishedCount_++;
  }
  return true;
}

void Accumulator::setHistoryDay(const int32_t day) {
  const int32_t span = static_cast<int32_t>(HISTORY_DAYS);
  if (today_ != NO_DAY) {
    if (day < today_ - (span - 1) || day > today_) return;
  } else {
    if (historyTop_ == NO_DAY) historyTop_ = day;
    if (day > historyTop_) {
      if (day - historyTop_ >= span) {
        std::memset(ring_, 0, sizeof(ring_));
      } else {
        for (int32_t d = historyTop_ + 1; d <= day; d++) {
          const size_t bit = ringBit(d);
          ring_[bit / 8] &= static_cast<uint8_t>(~(1u << (bit % 8)));
        }
      }
      historyTop_ = day;
    }
    if (day < historyTop_ - (span - 1)) return;
  }
  const size_t bit = ringBit(day);
  ring_[bit / 8] |= static_cast<uint8_t>(1u << (bit % 8));
}

bool Accumulator::historyBit(const int32_t day) const {
  const int32_t anchor = anchorDay();
  if (anchor == NO_DAY) return false;
  if (day < 0 || day > anchor || day < anchor - static_cast<int32_t>(HISTORY_DAYS - 1)) return false;
  const size_t bit = ringBit(day);
  return (ring_[bit / 8] >> (bit % 8) & 1) != 0;
}

int32_t Accumulator::anchorDay() const { return historyTop_; }

uint32_t Accumulator::longestHistoryRun() const {
  const int32_t anchor = anchorDay();
  if (anchor == NO_DAY) return 0;
  uint32_t best = 0;
  uint32_t run = 0;
  for (int32_t d = anchor - static_cast<int32_t>(HISTORY_DAYS - 1); d <= anchor; d++) {
    if (d >= 0 && historyBit(d)) {
      run++;
      if (run > best) best = run;
    } else {
      run = 0;
    }
  }
  return best;
}

bool Accumulator::add(const SessionLogReader::Session& s, const bool pagesKnown, const uint16_t forwardPages) {
  totals_.sessions++;
  totals_.seconds += s.seconds;
  if (s.seconds > totals_.longestSessionSeconds) totals_.longestSessionSeconds = s.seconds;
  if (pagesKnown) {
    totals_.pages += forwardPages;
    pagedSeconds_ += s.seconds;
  }

  bool finishedNow = false;
  if (s.fromBp < FINISHED_BP && s.toBp == FINISHED_BP) finishedNow = markFinished(s.doc);

  const int32_t day = localDay(s.start, s.utcOffsetMinutes);
  if (day == NO_DAY) {
    totals_.undatedSessions++;
    return finishedNow;
  }

  if (totals_.firstDay == NO_DAY || day < totals_.firstDay) totals_.firstDay = day;
  tod_[timeOfDay(localHour(s.start, s.utcOffsetMinutes))] += s.seconds;
  dow_[weekday(day)] += s.seconds;

  if (today_ != NO_DAY && day >= today_ - static_cast<int32_t>(RECENT_DAYS - 1) && day <= today_) {
    lastDaysSeconds_[day - (today_ - static_cast<int32_t>(RECENT_DAYS - 1))] += s.seconds;
  }

  // A day after today is a clock error: it would stop later real days from counting.
  const bool afterToday = today_ != NO_DAY && day > today_;
  if (!afterToday && (lastDay_ == NO_DAY || day > lastDay_)) {
    trackedDays_++;
    run_ = (lastDay_ != NO_DAY && day == lastDay_ + 1) ? run_ + 1 : 1;
    if (run_ > longestRun_) longestRun_ = run_;
    lastDay_ = day;
  }

  setHistoryDay(day);
  return finishedNow;
}

Totals Accumulator::totals() const {
  Totals t = totals_;
  t.avgSessionSeconds = t.sessions ? static_cast<uint32_t>(t.seconds / t.sessions) : 0;
  if (pagedSeconds_ > 0) {
    const uint64_t tenths = uint64_t{t.pages} * 600 / pagedSeconds_;
    t.pagesPerMinuteTenths = tenths > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(tenths);
  }
  uint32_t windowDays = 0;
  const int32_t anchor = anchorDay();
  if (anchor != NO_DAY) {
    for (size_t n = 0; n < HISTORY_DAYS; n++) {
      if (historyBit(anchor - static_cast<int32_t>(n))) windowDays++;
    }
  }
  t.readingDays = trackedDays_ > windowDays ? trackedDays_ : windowDays;
  return t;
}

bool Accumulator::screenDays(ScreenDays& out) const {
  if (!hasClockChip_ || today_ == NO_DAY) return false;
  out = ScreenDays{};
  uint64_t sum = 0;
  for (size_t i = 0; i < RECENT_DAYS; i++) {
    out.lastDaysSeconds[i] = lastDaysSeconds_[i];
    sum += lastDaysSeconds_[i];
  }
  out.todaySeconds = lastDaysSeconds_[RECENT_DAYS - 1];
  out.sevenDayAvgSeconds = static_cast<uint32_t>(sum / RECENT_DAYS);

  const int32_t sinceMonday = weekday(today_);
  for (int32_t d = today_ - sinceMonday; d <= today_; d++) {
    out.thisWeekSeconds += lastDaysSeconds_[d - (today_ - static_cast<int32_t>(RECENT_DAYS - 1))];
  }

  uint32_t current = 0;
  for (int32_t d = historyBit(today_) ? today_ : today_ - 1; d >= 0 && historyBit(d); d--) current++;
  out.currentStreak = current;
  uint32_t longest = longestRun_;
  const uint32_t historyRun = longestHistoryRun();
  if (historyRun > longest) longest = historyRun;
  if (current > longest) longest = current;
  out.longestStreak = longest;

  std::memcpy(out.tod, tod_, sizeof(tod_));
  std::memcpy(out.dow, dow_, sizeof(dow_));

  const int32_t monday0 = today_ - sinceMonday - static_cast<int32_t>(CALENDAR_DAYS - 7);
  for (size_t i = 0; i < CALENDAR_DAYS; i++) {
    const int32_t d = monday0 + static_cast<int32_t>(i);
    out.calendar[i] = (d >= 0 && d <= today_ && historyBit(d)) ? 1 : 0;
  }
  return true;
}

void Accumulator::snapshot(Snapshot& out) const {
  out = Snapshot{};
  out.sessions = totals_.sessions;
  out.seconds = totals_.seconds;
  out.pages = totals_.pages;
  out.completed = totals_.booksFinished;
  std::memcpy(out.tod, tod_, sizeof(tod_));
  std::memcpy(out.dow, dow_, sizeof(dow_));
  const int32_t anchor = anchorDay();
  out.anchorDay = anchor;
  const uint32_t historyRun = longestHistoryRun();
  out.streak = longestRun_ > historyRun ? longestRun_ : historyRun;
  if (anchor != NO_DAY) {
    for (size_t n = 0; n < HISTORY_DAYS; n++) {
      if (historyBit(anchor - static_cast<int32_t>(n))) out.history[n / 8] |= static_cast<uint8_t>(1u << (n % 8));
    }
  }
  encodeBase64(out.history, HISTORY_BYTES, out.historyB64, HISTORY_B64_SIZE);
}

}  // namespace StatsMath

#endif
