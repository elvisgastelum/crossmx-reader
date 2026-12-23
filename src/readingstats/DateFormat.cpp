#if CROSSMX_READING_STATS

#include "DateFormat.h"

#include <I18n.h>
#include <Logging.h>

#include <cstdio>
#include <cstring>

namespace DateFormat {
namespace {

constexpr StrId MONTH_NAMES[12] = {
    StrId::STR_RS_MONTH_1, StrId::STR_RS_MONTH_2,  StrId::STR_RS_MONTH_3,  StrId::STR_RS_MONTH_4,
    StrId::STR_RS_MONTH_5, StrId::STR_RS_MONTH_6,  StrId::STR_RS_MONTH_7,  StrId::STR_RS_MONTH_8,
    StrId::STR_RS_MONTH_9, StrId::STR_RS_MONTH_10, StrId::STR_RS_MONTH_11, StrId::STR_RS_MONTH_12,
};

constexpr uint16_t MAX_YEAR = 9999;

bool isLeapYear(unsigned year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

uint8_t daysInMonth(unsigned year, uint8_t month) {
  constexpr uint8_t DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return month == 2 && isLeapYear(year) ? 29 : DAYS[month - 1];
}

// Drops a trailing multi-byte sequence that lost bytes to truncation.
size_t trimPartialCodePoint(const char* buf, size_t len) {
  size_t start = len;
  while (start > 0 && (static_cast<uint8_t>(buf[start - 1]) & 0xC0) == 0x80) start--;
  if (start == 0) return len;
  const auto lead = static_cast<uint8_t>(buf[start - 1]);
  if (lead < 0xC0) return len;
  const size_t expected = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
  return len - (start - 1) < expected ? start - 1 : len;
}

// Appends to a fixed buffer, always leaving room for the NUL.
struct Writer {
  char* buf;
  size_t size;
  size_t len = 0;
  bool overflow = false;

  void put(char c) {
    if (len + 1 < size) {
      buf[len++] = c;
    } else {
      overflow = true;
    }
  }
  void putText(const char* text) {
    while (*text != '\0' && !overflow) put(*text++);
  }
  void putUnsigned(unsigned value) {
    char digits[10];  // UINT32_MAX has 10 digits
    size_t count = 0;
    do {
      digits[count++] = static_cast<char>('0' + value % 10);
      value /= 10;
    } while (value != 0 && count < sizeof(digits));
    while (count > 0) put(digits[--count]);
  }
  bool finish() {
    if (overflow) len = trimPartialCodePoint(buf, len);
    buf[len] = '\0';
    return !overflow;
  }
};

bool startsWith(const char* text, const char* prefix) { return strncmp(text, prefix, strlen(prefix)) == 0; }

// snprintf reports the full length; on overflow keep the cut text valid UTF-8.
bool finishPrintf(char* buf, size_t size, int written) {
  if (written < 0) {
    buf[0] = '\0';
    return false;
  }
  if (static_cast<size_t>(written) < size) return true;
  buf[trimPartialCodePoint(buf, size - 1)] = '\0';
  return false;
}

}  // namespace

bool expandDateTemplate(char* buf, size_t size, const char* tmpl, const char* monthName, unsigned day, unsigned year) {
  if (buf == nullptr || size == 0) return false;
  if (tmpl == nullptr || monthName == nullptr) {
    buf[0] = '\0';
    return false;
  }
  Writer out{buf, size};
  const char* p = tmpl;
  while (*p != '\0' && !out.overflow) {
    if (startsWith(p, "{month}")) {
      out.putText(monthName);
      p += 7;
    } else if (startsWith(p, "{day}")) {
      out.putUnsigned(day);
      p += 5;
    } else if (startsWith(p, "{year}")) {
      out.putUnsigned(year);
      p += 6;
    } else {
      out.put(*p++);
    }
  }
  return out.finish();
}

bool formatLongDate(char* buf, size_t size, uint16_t year, uint8_t month, uint8_t day) {
  if (buf == nullptr || size == 0) return false;
  if (year < 1 || year > MAX_YEAR || month < 1 || month > 12 || day < 1 || day > daysInMonth(year, month)) {
    LOG_ERR("DFMT", "Invalid date %u-%u-%u", static_cast<unsigned>(year), static_cast<unsigned>(month),
            static_cast<unsigned>(day));
    buf[0] = '\0';
    return false;
  }
  return expandDateTemplate(buf, size, tr(STR_RS_DATE_LONG), I18N.get(MONTH_NAMES[month - 1]), day, year);
}

bool formatShortDate(char* buf, size_t size, uint8_t month, uint8_t day) {
  if (buf == nullptr || size == 0) return false;
  buf[0] = '\0';
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;
  constexpr size_t MONTH_LETTERS = 3;
  char monthName[MONTH_LETTERS * 4 + 1];
  const char* name = I18N.get(MONTH_NAMES[month - 1]);
  size_t end = 0;
  for (size_t letters = 0; name[end] != '\0'; end++) {
    const bool startsLetter = (static_cast<uint8_t>(name[end]) & 0xC0) != 0x80;
    if (startsLetter && ++letters > MONTH_LETTERS) break;
    monthName[end] = name[end];
  }
  monthName[end] = '\0';
  return expandDateTemplate(buf, size, tr(STR_RS_DATE_SHORT), monthName, day, 0);
}

bool formatMonthYear(char* buf, size_t size, uint16_t year, uint8_t month) {
  if (buf == nullptr || size == 0) return false;
  buf[0] = '\0';
  if (year < 1 || year > MAX_YEAR || month < 1 || month > 12) return false;
  return expandDateTemplate(buf, size, tr(STR_RS_MONTH_YEAR), I18N.get(MONTH_NAMES[month - 1]), 0, year);
}

bool formatDuration(char* buf, size_t size, uint32_t seconds) {
  if (buf == nullptr || size == 0) return false;
  const uint32_t minutes = seconds / 60;
  const uint32_t hours = minutes / 60;
  // Casts keep %u correct where uint32_t is unsigned long (ESP32 RISC-V).
  const int written = hours > 0 ? snprintf(buf, size, tr(STR_RS_DURATION_HM), static_cast<unsigned>(hours),
                                           static_cast<unsigned>(minutes % 60))
                                : snprintf(buf, size, tr(STR_RS_DURATION_M), static_cast<unsigned>(minutes));
  return finishPrintf(buf, size, written);
}

}  // namespace DateFormat

#endif
