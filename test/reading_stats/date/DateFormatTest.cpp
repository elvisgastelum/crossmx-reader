#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#include "DateFormat.h"

// Counts global allocations so the no-heap contract can be asserted.
static size_t g_allocCount = 0;

void* operator new(size_t n) {
  g_allocCount++;
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void* operator new[](size_t n) {
  g_allocCount++;
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

namespace {

class DateFormatTest : public ::testing::Test {
 protected:
  void SetUp() override { I18N.setLanguage(Language::EN); }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

std::string longDate(uint16_t y, uint8_t m, uint8_t d) {
  char buf[64];
  EXPECT_TRUE(DateFormat::formatLongDate(buf, sizeof(buf), y, m, d));
  return buf;
}

std::string duration(uint32_t s) {
  char buf[64];
  EXPECT_TRUE(DateFormat::formatDuration(buf, sizeof(buf), s));
  return buf;
}

// Expects false and an empty string for an invalid date.
void expectInvalid(uint16_t y, uint8_t m, uint8_t d) {
  char buf[64];
  memset(buf, 'x', sizeof(buf));
  EXPECT_FALSE(DateFormat::formatLongDate(buf, sizeof(buf), y, m, d)) << y << "-" << int(m) << "-" << int(d);
  EXPECT_STREQ("", buf);
}

std::string expand(size_t size, const char* tmpl, const char* month, unsigned day, unsigned year, bool* ok = nullptr) {
  char buf[64];
  memset(buf, 'x', sizeof(buf));
  const bool r = DateFormat::expandDateTemplate(buf, size, tmpl, month, day, year);
  if (ok) *ok = r;
  return buf;
}

TEST_F(DateFormatTest, LongDateEnglish) { EXPECT_EQ("December 15, 2026", longDate(2026, 12, 15)); }

TEST_F(DateFormatTest, AllEnglishMonths) {
  const char* names[12] = {"January", "February", "March",     "April",   "May",      "June",
                           "July",    "August",   "September", "October", "November", "December"};
  for (int m = 1; m <= 12; m++) {
    EXPECT_EQ(std::string(names[m - 1]) + " 1, 2026", longDate(2026, static_cast<uint8_t>(m), 1));
  }
}

TEST_F(DateFormatTest, LongDateSpanish) {
  I18N.setLanguage(Language::ES);
  EXPECT_EQ("15 de diciembre de 2026", longDate(2026, 12, 15));
  EXPECT_EQ("1 de enero de 2026", longDate(2026, 1, 1));
}

TEST_F(DateFormatTest, FrenchFallsBackToEnglish) {
  I18N.setLanguage(Language::FR);
  EXPECT_EQ("December 15, 2026", longDate(2026, 12, 15));
}

TEST_F(DateFormatTest, InvalidMonthOrDay) {
  expectInvalid(2026, 0, 15);
  expectInvalid(2026, 13, 15);
  expectInvalid(2026, 255, 15);
  expectInvalid(2026, 12, 0);
  expectInvalid(2026, 12, 32);
  expectInvalid(2026, 12, 255);
  expectInvalid(2026, 4, 31);
}

TEST_F(DateFormatTest, LeapYears) {
  expectInvalid(2025, 2, 29);
  expectInvalid(1900, 2, 29);
  EXPECT_EQ("February 29, 2024", longDate(2024, 2, 29));
  EXPECT_EQ("February 29, 2000", longDate(2000, 2, 29));
}

TEST_F(DateFormatTest, YearRange) {
  expectInvalid(0, 1, 1);
  expectInvalid(10000, 1, 1);
  expectInvalid(65535, 1, 1);
  EXPECT_EQ("January 1, 1", longDate(1, 1, 1));
  EXPECT_EQ("December 31, 9999", longDate(9999, 12, 31));
}

TEST_F(DateFormatTest, BufferSizeZeroAndNull) {
  char buf[8];
  memset(buf, 'x', sizeof(buf));
  EXPECT_FALSE(DateFormat::formatLongDate(buf, 0, 2026, 12, 15));
  EXPECT_EQ('x', buf[0]);
  EXPECT_FALSE(DateFormat::formatLongDate(nullptr, 0, 2026, 12, 15));
  EXPECT_FALSE(DateFormat::formatLongDate(nullptr, 10, 2026, 12, 15));
  EXPECT_FALSE(DateFormat::formatDuration(nullptr, 0, 60));
  EXPECT_FALSE(DateFormat::formatDuration(nullptr, 10, 60));
  EXPECT_FALSE(DateFormat::expandDateTemplate(nullptr, 0, "{day}", "m", 1, 1));
  EXPECT_FALSE(DateFormat::expandDateTemplate(nullptr, 10, "{day}", "m", 1, 1));
}

TEST_F(DateFormatTest, BufferSizeOne) {
  char buf[1] = {'x'};
  EXPECT_FALSE(DateFormat::formatLongDate(buf, 1, 2026, 12, 15));
  EXPECT_STREQ("", buf);
}

TEST_F(DateFormatTest, LongDateExactFitAndOneShort) {
  char buf[32];
  const size_t len = strlen("December 15, 2026");
  memset(buf, 'x', sizeof(buf));
  EXPECT_TRUE(DateFormat::formatLongDate(buf, len + 1, 2026, 12, 15));
  EXPECT_STREQ("December 15, 2026", buf);
  memset(buf, 'x', sizeof(buf));
  EXPECT_FALSE(DateFormat::formatLongDate(buf, len, 2026, 12, 15));
  EXPECT_STREQ("December 15, 202", buf);
}

TEST_F(DateFormatTest, TruncationKeepsTwoByteCharIntact) {
  const char* month = "S\xC3\xA1";
  bool ok = true;
  EXPECT_EQ("S", expand(3, "{month}", month, 1, 1, &ok));
  EXPECT_FALSE(ok);
  EXPECT_EQ("S\xC3\xA1", expand(4, "{month}", month, 1, 1, &ok));
  EXPECT_TRUE(ok);
}

TEST_F(DateFormatTest, TruncationKeepsThreeByteCharIntact) {
  const char* tmpl = "a\xE2\x82\xAC";  // "a" + euro sign
  bool ok = true;
  EXPECT_EQ("a", expand(3, tmpl, "m", 1, 1, &ok));  // lead byte only
  EXPECT_FALSE(ok);
  EXPECT_EQ("a", expand(4, tmpl, "m", 1, 1, &ok));  // lead + one continuation
  EXPECT_FALSE(ok);
  EXPECT_EQ(tmpl, expand(5, tmpl, "m", 1, 1, &ok));
  EXPECT_TRUE(ok);
}

TEST_F(DateFormatTest, TemplateMissingToken) { EXPECT_EQ("May 2026", expand(64, "{month} {year}", "May", 7, 2026)); }

TEST_F(DateFormatTest, TemplateUnknownAndUnterminatedTokens) {
  EXPECT_EQ("{foo} 7", expand(64, "{foo} {day}", "May", 7, 2026));
  EXPECT_EQ("{day", expand(64, "{day", "May", 7, 2026));
  EXPECT_EQ("{", expand(64, "{", "May", 7, 2026));
  EXPECT_EQ("}", expand(64, "}", "May", 7, 2026));
}

TEST_F(DateFormatTest, TemplateRepeatedTokens) { EXPECT_EQ("7/7", expand(64, "{day}/{day}", "May", 7, 2026)); }

TEST_F(DateFormatTest, TemplateEmptyAndNull) {
  bool ok = false;
  EXPECT_EQ("", expand(64, "", "May", 7, 2026, &ok));
  EXPECT_TRUE(ok);
  EXPECT_EQ("", expand(64, nullptr, "May", 7, 2026, &ok));
  EXPECT_FALSE(ok);
  EXPECT_EQ("", expand(64, "{day}", nullptr, 7, 2026, &ok));
  EXPECT_FALSE(ok);
}

TEST_F(DateFormatTest, TemplateNumbers) {
  EXPECT_EQ("0 0", expand(64, "{day} {year}", "May", 0, 0));
  EXPECT_EQ("4294967295 4294967295", expand(64, "{day} {year}", "May", 4294967295u, 4294967295u));
}

TEST_F(DateFormatTest, ShortDateAndMonthYear) {
  char buf[32];
  EXPECT_TRUE(DateFormat::formatShortDate(buf, sizeof(buf), 12, 21));
  EXPECT_STREQ("Dec 21", buf);
  EXPECT_TRUE(DateFormat::formatShortDate(buf, sizeof(buf), 5, 1));
  EXPECT_STREQ("May 1", buf);
  EXPECT_TRUE(DateFormat::formatMonthYear(buf, sizeof(buf), 2026, 12));
  EXPECT_STREQ("December 2026", buf);
  I18N.setLanguage(Language::ES);
  EXPECT_TRUE(DateFormat::formatShortDate(buf, sizeof(buf), 9, 30));
  EXPECT_STREQ("30 sep", buf);
  EXPECT_TRUE(DateFormat::formatMonthYear(buf, sizeof(buf), 2026, 12));
  EXPECT_STREQ("diciembre de 2026", buf);
}

TEST_F(DateFormatTest, ShortDateAndMonthYearInvalid) {
  char buf[32] = "x";
  EXPECT_FALSE(DateFormat::formatShortDate(buf, sizeof(buf), 0, 1));
  EXPECT_STREQ("", buf);
  EXPECT_FALSE(DateFormat::formatShortDate(buf, sizeof(buf), 13, 1));
  EXPECT_FALSE(DateFormat::formatShortDate(buf, sizeof(buf), 1, 0));
  EXPECT_FALSE(DateFormat::formatShortDate(buf, sizeof(buf), 1, 32));
  EXPECT_FALSE(DateFormat::formatShortDate(buf, 4, 12, 21));
  EXPECT_STREQ("Dec", buf);
  EXPECT_FALSE(DateFormat::formatShortDate(nullptr, 10, 12, 21));
  EXPECT_FALSE(DateFormat::formatMonthYear(buf, sizeof(buf), 0, 1));
  EXPECT_STREQ("", buf);
  EXPECT_FALSE(DateFormat::formatMonthYear(buf, sizeof(buf), 2026, 0));
  EXPECT_FALSE(DateFormat::formatMonthYear(buf, sizeof(buf), 2026, 13));
  EXPECT_FALSE(DateFormat::formatMonthYear(nullptr, 10, 2026, 1));
}

TEST_F(DateFormatTest, DurationEnglish) {
  EXPECT_EQ("0m", duration(0));
  EXPECT_EQ("0m", duration(59));
  EXPECT_EQ("1m", duration(60));
  EXPECT_EQ("14m", duration(14 * 60));
  EXPECT_EQ("59m", duration(3599));
  EXPECT_EQ("1h 00m", duration(3600));
  EXPECT_EQ("2h 00m", duration(2 * 3600));
  EXPECT_EQ("2h 05m", duration(2 * 3600 + 5 * 60));
  EXPECT_EQ("71h 03m", duration(71 * 3600 + 3 * 60));
  EXPECT_EQ("1193046h 28m", duration(4294967295u));
}

TEST_F(DateFormatTest, DurationSpanish) {
  I18N.setLanguage(Language::ES);
  EXPECT_EQ("0 min", duration(0));
  EXPECT_EQ("2 h 05 min", duration(125 * 60));
  EXPECT_EQ("1 h 00 min", duration(3600));
}

TEST_F(DateFormatTest, DurationFrenchFallsBackToEnglish) {
  I18N.setLanguage(Language::FR);
  EXPECT_EQ("2h 05m", duration(125 * 60));
}

TEST_F(DateFormatTest, DurationBuffer) {
  char buf[16];
  memset(buf, 'x', sizeof(buf));
  EXPECT_FALSE(DateFormat::formatDuration(buf, 0, 125 * 60));
  EXPECT_EQ('x', buf[0]);

  EXPECT_FALSE(DateFormat::formatDuration(buf, 4, 125 * 60));
  EXPECT_STREQ("2h ", buf);

  memset(buf, 'x', sizeof(buf));
  EXPECT_TRUE(DateFormat::formatDuration(buf, strlen("2h 05m") + 1, 125 * 60));
  EXPECT_STREQ("2h 05m", buf);
}

TEST_F(DateFormatTest, NoHeapAllocation) {
  char buf[64];
  for (Language lang : {Language::EN, Language::ES}) {
    I18N.setLanguage(lang);
    g_allocCount = 0;
    EXPECT_TRUE(DateFormat::formatLongDate(buf, sizeof(buf), 2026, 12, 15));
    EXPECT_FALSE(DateFormat::formatLongDate(buf, sizeof(buf), 2026, 13, 15));
    EXPECT_FALSE(DateFormat::formatLongDate(buf, 8, 2026, 12, 15));
    EXPECT_TRUE(DateFormat::formatDuration(buf, sizeof(buf), 125 * 60));
    EXPECT_TRUE(DateFormat::formatDuration(buf, sizeof(buf), 42));
    EXPECT_FALSE(DateFormat::formatDuration(buf, 4, 125 * 60));
    EXPECT_TRUE(DateFormat::expandDateTemplate(buf, sizeof(buf), "{month} {day}, {year}", "May", 7, 2026));
    EXPECT_EQ(0u, g_allocCount);
  }
}

}  // namespace
