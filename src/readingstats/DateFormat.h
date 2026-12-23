#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

// Localized date and duration text for the reading-stats screens.
// All functions write into the caller's buffer and never allocate. When size > 0
// the output is always NUL-terminated; on overflow it is cut at a UTF-8 code
// point boundary. They return true only when the input was valid and the whole
// text fit. Invalid input writes an empty string.
namespace DateFormat {

// "December 15, 2026" / "15 de diciembre de 2026", from STR_RS_DATE_LONG and
// the STR_RS_MONTH_1..12 names in the current I18n language. Valid: year 1..9999,
// month 1..12, day 1..days in that month (Gregorian leap years).
bool formatLongDate(char* buf, size_t size, uint16_t year, uint8_t month, uint8_t day);

// "Dec 21" / "21 dic", from STR_RS_DATE_SHORT and the first three letters of the month name.
// Valid: month 1..12, day 1..31.
bool formatShortDate(char* buf, size_t size, uint8_t month, uint8_t day);

// "December 2026" / "diciembre de 2026", from STR_RS_MONTH_YEAR. Valid: year 1..9999, month 1..12.
bool formatMonthYear(char* buf, size_t size, uint16_t year, uint8_t month);

// Replaces {month}, {day} and {year} in tmpl. Unknown or unterminated tokens
// are copied as written; a token absent from tmpl is simply not printed.
bool expandDateTemplate(char* buf, size_t size, const char* tmpl, const char* monthName, unsigned day, unsigned year);

// Whole minutes, rounded down: "2h 05m" (STR_RS_DURATION_HM) from one hour up,
// otherwise "14m" (STR_RS_DURATION_M). 0 seconds gives "0m".
bool formatDuration(char* buf, size_t size, uint32_t seconds);

}  // namespace DateFormat

#endif
