#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include "StatsMath.h"

// Upload layout: crosspoint-sync docs/API.md at commit e1049f8f1b06f1c87f8094e87935a7e76da0f411:
// tod = [morning, afternoon, evening, night], bit N = anchor_day - N, LSB-first, 730 days / 92 bytes.

namespace {

using StatsMath::Accumulator;
using StatsMath::NO_DAY;
using StatsMath::ScreenDays;
using StatsMath::Snapshot;

constexpr int64_t DAY = 86400;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC

const char* const DOC_A = "0123456789abcdef0123456789abcdef";
const char* const DOC_A_UPPER = "0123456789ABCDEF0123456789ABCDEF";
const char* const DOC_B = "fedcba9876543210fedcba9876543210";

// Start time of a local day at a given hour with offset 0.
int64_t at(const int32_t day, const int hour = 12, const int minute = 0) {
  return EPOCH + int64_t{day} * DAY + hour * 3600 + minute * 60;
}

SessionLogReader::Session make(const int64_t start, const uint32_t seconds = 600, const int16_t offset = 0) {
  SessionLogReader::Session s{};
  std::strcpy(s.doc, DOC_A);
  s.start = start;
  s.seconds = seconds;
  s.utcOffsetMinutes = offset;
  s.fromBp = 0;
  s.toBp = 100;
  return s;
}

SessionLogReader::Session finishing(const char* doc, const uint16_t from, const uint16_t to, const int64_t start) {
  SessionLogReader::Session s = make(start);
  std::strcpy(s.doc, doc);
  s.fromBp = from;
  s.toBp = to;
  return s;
}

// Accumulator is about 4 KB: keep it off the test stack.
struct Acc {
  Acc(const bool clock, const int32_t today) : acc(new Accumulator(clock, today)) {}
  ~Acc() { delete acc; }
  Accumulator* operator->() { return acc; }
  Accumulator* acc;
};

bool bit(const Snapshot& s, const size_t n) { return (s.history[n / 8] >> (n % 8) & 1) != 0; }

size_t bitCount(const Snapshot& s) {
  size_t count = 0;
  for (size_t n = 0; n < StatsMath::HISTORY_DAYS; n++) count += bit(s, n) ? 1 : 0;
  return count;
}

constexpr int32_t TODAY = 5000;

}  // namespace

TEST(StatsMathDays, EpochIsDayZeroSaturday) {
  EXPECT_EQ(0, StatsMath::localDay(EPOCH, 0));
  EXPECT_EQ(5, StatsMath::weekday(0));
  EXPECT_EQ(6, StatsMath::weekday(1));
  EXPECT_EQ(0, StatsMath::weekday(2));
  EXPECT_EQ(1, StatsMath::localDay(EPOCH + DAY, 0));
}

TEST(StatsMathDays, BeforeYear2000IsNoDay) {
  EXPECT_EQ(NO_DAY, StatsMath::localDay(EPOCH - 1, 0));
  EXPECT_EQ(NO_DAY, StatsMath::localDay(0, 0));
  // 2000-01-01 00:30 UTC at UTC-1 is still 1999-12-31 locally.
  EXPECT_EQ(NO_DAY, StatsMath::localDay(EPOCH + 1800, -60));
}

TEST(StatsMathDays, OffsetMovesLocalDay) {
  const int64_t t = EPOCH + 10 * DAY + 23 * 3600 + 30 * 60;  // 23:30 UTC
  EXPECT_EQ(10, StatsMath::localDay(t, 0));
  EXPECT_EQ(11, StatsMath::localDay(t, 60));
  EXPECT_EQ(23, StatsMath::localHour(t, 0));
  EXPECT_EQ(0, StatsMath::localHour(t, 60));
  EXPECT_EQ(17, StatsMath::localHour(t, -360));
  EXPECT_EQ(10, StatsMath::localDay(t, -360));
}

// Sets the process time zone for one test and restores it afterwards.
class ScopedTimeZone {
 public:
  explicit ScopedTimeZone(const char* tz) {
    const char* old = std::getenv("TZ");
    hadOld_ = old != nullptr;
    if (hadOld_) old_ = old;
    setenv("TZ", tz, 1);
    tzset();
  }
  ~ScopedTimeZone() {
    if (hadOld_) {
      setenv("TZ", old_.c_str(), 1);
    } else {
      unsetenv("TZ");
    }
    tzset();
  }

 private:
  bool hadOld_ = false;
  std::string old_;
};

// The session log writes tz as the zone offset at the start time, clamped to
// -720..840 (ReadingSessionLog.cpp utcOffsetMinutes); the helper must match it.
TEST(StatsMathToday, OffsetFollowsTheSessionLogRule) {
  const int64_t winter = at(9131);  // 2024-12-31 12:00 UTC
  const int64_t summer = at(9312);  // 2025-06-30 12:00 UTC
  {
    ScopedTimeZone tz("UTC0");
    EXPECT_EQ(0, StatsMath::utcOffsetMinutesAt(winter));
  }
  {
    ScopedTimeZone tz("EST5EDT,M3.2.0,M11.1.0");
    EXPECT_EQ(-300, StatsMath::utcOffsetMinutesAt(winter));
    EXPECT_EQ(-240, StatsMath::utcOffsetMinutesAt(summer));
  }
  {
    ScopedTimeZone tz("IST-5:30");
    EXPECT_EQ(330, StatsMath::utcOffsetMinutesAt(winter));
  }
  {
    ScopedTimeZone tz("FAR-15");
    EXPECT_EQ(840, StatsMath::utcOffsetMinutesAt(winter));
  }
  {
    ScopedTimeZone tz("FAR13");
    EXPECT_EQ(-720, StatsMath::utcOffsetMinutesAt(winter));
  }
}

TEST(StatsMathToday, TodayUsesTheLocalDateOfNow) {
  ScopedTimeZone tz("EST5EDT,M3.2.0,M11.1.0");
  // 2025-01-01 03:00 UTC is still 2024-12-31 in New York.
  EXPECT_EQ(9131, StatsMath::today(true, at(9132, 3)));
  EXPECT_EQ(9132, StatsMath::today(true, at(9132, 12)));
}

TEST(StatsMathToday, NoClockOrNoDateIsNoDay) {
  ScopedTimeZone tz("UTC0");
  EXPECT_EQ(NO_DAY, StatsMath::today(false, at(9131)));
  EXPECT_EQ(NO_DAY, StatsMath::today(true, 0));          // clockNow() before any clock is set
  EXPECT_EQ(NO_DAY, StatsMath::today(true, EPOCH - 1));  // the chip reads before 2000
  EXPECT_EQ(int32_t{0}, StatsMath::today(true, EPOCH));
}

TEST(StatsMathToday, KnownTimeNeedsNoChip) {
  ScopedTimeZone tz("EST5EDT,M3.2.0,M11.1.0");
  EXPECT_EQ(9131, StatsMath::today(at(9132, 3)));
  EXPECT_EQ(9132, StatsMath::today(at(9132, 12)));
  EXPECT_EQ(NO_DAY, StatsMath::today(int64_t{0}));  // never synced
  EXPECT_EQ(NO_DAY, StatsMath::today(EPOCH - 1));
}

TEST(StatsMathDays, TimeOfDayEdges) {
  EXPECT_EQ(StatsMath::NIGHT, StatsMath::timeOfDay(0));
  EXPECT_EQ(StatsMath::NIGHT, StatsMath::timeOfDay(5));
  EXPECT_EQ(StatsMath::MORNING, StatsMath::timeOfDay(6));
  EXPECT_EQ(StatsMath::MORNING, StatsMath::timeOfDay(11));
  EXPECT_EQ(StatsMath::AFTERNOON, StatsMath::timeOfDay(12));
  EXPECT_EQ(StatsMath::AFTERNOON, StatsMath::timeOfDay(17));
  EXPECT_EQ(StatsMath::EVENING, StatsMath::timeOfDay(18));
  EXPECT_EQ(StatsMath::EVENING, StatsMath::timeOfDay(23));
}

TEST(StatsMathBase64, KnownVectors) {
  char out[16];
  const auto enc = [&](const char* in) {
    EXPECT_TRUE(StatsMath::encodeBase64(reinterpret_cast<const uint8_t*>(in), std::strlen(in), out, sizeof(out)));
    return std::string(out);
  };
  EXPECT_EQ("", enc(""));
  EXPECT_EQ("Zg==", enc("f"));
  EXPECT_EQ("Zm8=", enc("fo"));
  EXPECT_EQ("Zm9v", enc("foo"));
  EXPECT_EQ("Zm9vYmFy", enc("foobar"));
}

TEST(StatsMathBase64, TooSmallBufferWritesEmpty) {
  char out[4] = {'x', 'x', 'x', 'x'};
  const uint8_t data[3] = {'f', 'o', 'o'};
  EXPECT_FALSE(StatsMath::encodeBase64(data, 3, out, sizeof(out)));  // needs 5
  EXPECT_EQ('\0', out[0]);
  EXPECT_FALSE(StatsMath::encodeBase64(data, 3, out, 0));
}

TEST(StatsMathBase64, ZeroHistory) {
  uint8_t zeros[StatsMath::HISTORY_BYTES] = {};
  char out[StatsMath::HISTORY_B64_SIZE];
  ASSERT_TRUE(StatsMath::encodeBase64(zeros, sizeof(zeros), out, sizeof(out)));
  EXPECT_EQ(124u, std::strlen(out));
  // 92 bytes end with a 2-byte group, so the last character is padding.
  EXPECT_EQ(std::string(123, 'A') + "=", std::string(out));
}

TEST(StatsMathEmpty, WithClock) {
  Acc a(true, TODAY);
  const StatsMath::Totals t = a->totals();
  EXPECT_EQ(0u, t.sessions);
  EXPECT_EQ(0u, t.seconds);
  EXPECT_EQ(0u, t.avgSessionSeconds);
  EXPECT_EQ(0u, t.pagesPerMinuteTenths);
  EXPECT_EQ(0u, t.readingDays);
  EXPECT_EQ(NO_DAY, t.firstDay);

  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(0u, d.todaySeconds);
  EXPECT_EQ(0u, d.currentStreak);
  EXPECT_EQ(0u, d.longestStreak);

  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(TODAY, s.anchorDay);
  EXPECT_EQ(0u, bitCount(s));
}

TEST(StatsMathEmpty, NoClockNoSessions) {
  Acc a(false, NO_DAY);
  ScreenDays d;
  EXPECT_FALSE(a->screenDays(d));
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(NO_DAY, s.anchorDay);
  EXPECT_EQ(0u, bitCount(s));
  EXPECT_EQ(std::string(123, 'A') + "=", std::string(s.historyB64));
}

TEST(StatsMathTotals, SessionsSecondsAveragePages) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY), 600), true, 20);
  a->add(make(at(TODAY - 1), 1200), true, 10);
  a->add(make(at(TODAY - 2), 300), false, 99);  // no sidecar record: pages ignored
  const StatsMath::Totals t = a->totals();
  EXPECT_EQ(3u, t.sessions);
  EXPECT_EQ(2100u, t.seconds);
  EXPECT_EQ(700u, t.avgSessionSeconds);
  EXPECT_EQ(1200u, t.longestSessionSeconds);
  EXPECT_EQ(30u, t.pages);
  // 30 pages in 1800 s = 1 page/min = 10 tenths.
  EXPECT_EQ(10u, t.pagesPerMinuteTenths);
  EXPECT_EQ(3u, t.readingDays);
  EXPECT_EQ(TODAY - 2, t.firstDay);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(3u, s.sessions);
  EXPECT_EQ(2100u, s.seconds);
  EXPECT_EQ(30u, s.pages);
}

TEST(StatsMathFinished, RuleStartsAt98Percent) {
  EXPECT_FALSE(StatsMath::isFinished(0));
  EXPECT_FALSE(StatsMath::isFinished(9700));
  EXPECT_FALSE(StatsMath::isFinished(9799));
  EXPECT_TRUE(StatsMath::isFinished(9800));
  EXPECT_TRUE(StatsMath::isFinished(10000));
}

TEST(StatsMathFinished, ServerFinishWinsOverLocalProgress) {
  EXPECT_TRUE(StatsMath::isFinished(9700, true));  // finished_at: a date or a manual status
  EXPECT_FALSE(StatsMath::isFinished(9700, false));
  EXPECT_TRUE(StatsMath::isFinished(9800, false));  // no server date yet
}

TEST(StatsMathFinished, SessionsFinishAt98PercentOnce) {
  Acc a(true, TODAY);
  EXPECT_FALSE(a->add(finishing(DOC_A, 9000, 9700, at(TODAY - 9)), false, 0));
  EXPECT_TRUE(a->add(finishing(DOC_A, 9700, 9800, at(TODAY - 8)), false, 0));
  EXPECT_FALSE(a->add(finishing(DOC_A, 9800, 10000, at(TODAY - 7)), false, 0));  // same finish
  // The session that crossed 98% is not in the log.
  EXPECT_TRUE(a->add(finishing(DOC_B, 9900, 10000, at(TODAY - 6)), false, 0));
  EXPECT_EQ(2u, a->totals().booksFinished);
}

TEST(StatsMathFinished, CountsOnceAndReturnsTrue) {
  Acc a(true, TODAY);
  EXPECT_TRUE(a->add(finishing(DOC_A, 9000, 10000, at(TODAY - 10)), false, 0));
  EXPECT_FALSE(a->add(finishing(DOC_A, 0, 10000, at(TODAY - 5)), false, 0));      // reread
  EXPECT_FALSE(a->add(finishing(DOC_A, 10000, 10000, at(TODAY - 4)), false, 0));  // reopened at the end
  EXPECT_EQ(1u, a->totals().booksFinished);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(1u, s.completed);
}

TEST(StatsMathFinished, ReopenAtEndAloneDoesNotCount) {
  Acc a(true, TODAY);
  EXPECT_FALSE(a->add(finishing(DOC_A, 10000, 10000, at(TODAY)), false, 0));
  EXPECT_EQ(0u, a->totals().booksFinished);
}

TEST(StatsMathFinished, HexCaseInsensitiveAndDistinctDocs) {
  Acc a(true, TODAY);
  EXPECT_TRUE(a->add(finishing(DOC_A, 0, 10000, at(TODAY - 3)), false, 0));
  EXPECT_FALSE(a->add(finishing(DOC_A_UPPER, 0, 10000, at(TODAY - 2)), false, 0));
  EXPECT_TRUE(a->add(finishing(DOC_B, 0, 10000, at(TODAY - 1)), false, 0));
  EXPECT_EQ(2u, a->totals().booksFinished);
}

TEST(StatsMathFinished, InvalidHexNotCounted) {
  Acc a(true, TODAY);
  EXPECT_FALSE(a->add(finishing("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", 0, 10000, at(TODAY)), false, 0));
  EXPECT_EQ(0u, a->totals().booksFinished);
}

TEST(StatsMathFinished, UndatedSessionStillFinishes) {
  Acc a(false, NO_DAY);
  EXPECT_TRUE(a->add(finishing(DOC_A, 0, 10000, 1000), false, 0));
  const StatsMath::Totals t = a->totals();
  EXPECT_EQ(1u, t.booksFinished);
  EXPECT_EQ(1u, t.undatedSessions);
}

TEST(StatsMathDayEdges, MidnightSplitsDays) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY, 23, 59), 100), false, 0);
  a->add(make(at(TODAY + 1, 0, 0), 50), false, 0);  // next day: after today, not on screen
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(100u, d.todaySeconds);
  EXPECT_EQ(1u, a->totals().readingDays);  // a day after today does not count
}

TEST(StatsMathDayEdges, FutureSessionDoesNotStopLaterDays) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY + 400)), false, 0);  // clock once read a future date
  for (int32_t d = TODAY - 1000; d <= TODAY - 990; d++) a->add(make(at(d)), false, 0);
  const auto t = a->totals();
  EXPECT_EQ(11u, t.readingDays);  // outside the 730-day window: only the run tracker sees them
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(11u, s.streak);
}

TEST(StatsMathDays, CorruptHugeStartIsUndated) {
  EXPECT_EQ(NO_DAY, StatsMath::localDay(INT64_MAX, 840));
  EXPECT_EQ(NO_DAY, StatsMath::localDay(int64_t{1000000000000000}, 0));
  EXPECT_EQ(NO_DAY, StatsMath::localDay(StatsMath::MAX_DATED_START, 0));
  EXPECT_NE(NO_DAY, StatsMath::localDay(StatsMath::MAX_DATED_START - 1, 0));
  for (const int64_t start : {INT64_MAX, int64_t{1000000000000000}}) {
    Acc a(false, NO_DAY);
    a->add(make(at(100)), false, 0);
    a->add(make(start), false, 0);
    const auto t = a->totals();
    EXPECT_EQ(2u, t.sessions);
    EXPECT_EQ(1u, t.undatedSessions);
    EXPECT_EQ(1u, t.readingDays);
    Snapshot s;
    a->snapshot(s);
    EXPECT_EQ(100, s.anchorDay);
    EXPECT_TRUE(bit(s, 0));
    EXPECT_EQ(1u, bitCount(s));
  }
}

TEST(StatsMathDayEdges, SessionUsesItsOwnOffset) {
  Acc a(true, TODAY);
  // 23:30 UTC on TODAY-1 is TODAY at UTC+1, but TODAY-1 at UTC+0.
  const int64_t t = at(TODAY - 1, 23, 30);
  a->add(make(t, 100, 60), false, 0);
  a->add(make(t, 40, 0), false, 0);
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(100u, d.lastDaysSeconds[6]);
  EXPECT_EQ(40u, d.lastDaysSeconds[5]);
  EXPECT_EQ(100u, d.tod[StatsMath::NIGHT]);
  EXPECT_EQ(40u, d.tod[StatsMath::EVENING]);
}

TEST(StatsMathStreaks, ConsecutiveAndGap) {
  Acc a(true, TODAY);
  for (int32_t d = TODAY - 9; d <= TODAY - 5; d++) a->add(make(at(d)), false, 0);  // 5 days
  for (int32_t d = TODAY - 2; d <= TODAY; d++) a->add(make(at(d)), false, 0);      // 3 days
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(3u, d.currentStreak);
  EXPECT_EQ(5u, d.longestStreak);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(5u, s.streak);
}

TEST(StatsMathStreaks, TodayUnreadCountsFromYesterday) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY - 2)), false, 0);
  a->add(make(at(TODAY - 1)), false, 0);
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(2u, d.currentStreak);
  a->add(make(at(TODAY)), false, 0);
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(3u, d.currentStreak);
}

// A held session is logged when it is dated: after newer days.
TEST(StatsMathStreaks, LateOlderDayFillsTheGap) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY - 3)), false, 0);
  a->add(make(at(TODAY - 1)), false, 0);
  a->add(make(at(TODAY)), false, 0);
  a->add(make(at(TODAY - 2)), false, 0);  // logged late
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(4u, d.currentStreak);
  EXPECT_EQ(4u, d.longestStreak);
  EXPECT_EQ(4u, a->totals().readingDays);
  a->add(make(at(TODAY - 2, 20)), false, 0);  // a second late session on that day
  EXPECT_EQ(4u, a->totals().readingDays);
}

TEST(StatsMathStreaks, BrokenStreakIsZero) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY - 3)), false, 0);
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(0u, d.currentStreak);
  EXPECT_EQ(1u, d.longestStreak);
}

TEST(StatsMathWeek, ThisWeekOnlyMondayToToday) {
  // Choose today as a Thursday so Monday is 3 days back.
  int32_t today = TODAY;
  while (StatsMath::weekday(today) != 3) today++;
  Acc a(true, today);
  a->add(make(at(today - 4), 1000), false, 0);  // previous Sunday... Mon-4? outside week
  a->add(make(at(today - 3), 100), false, 0);   // Monday
  a->add(make(at(today - 1), 200), false, 0);
  a->add(make(at(today), 300), false, 0);
  a->add(make(at(today + 2), 5000), false, 0);  // after today: ignored on screen
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(600u, d.thisWeekSeconds);
  EXPECT_EQ(300u, d.todaySeconds);
  EXPECT_EQ((1000u + 100 + 200 + 300) / 7, d.sevenDayAvgSeconds);
  EXPECT_EQ(1000u, d.lastDaysSeconds[2]);  // today-4
  EXPECT_EQ(100u, d.lastDaysSeconds[3]);
  EXPECT_EQ(200u, d.lastDaysSeconds[5]);
  EXPECT_EQ(300u, d.lastDaysSeconds[6]);
}

TEST(StatsMathWeek, SundayTodayCoversWholeWeek) {
  int32_t today = TODAY;
  while (StatsMath::weekday(today) != 6) today++;
  Acc a(true, today);
  a->add(make(at(today - 6), 70), false, 0);  // Monday
  a->add(make(at(today - 7), 999), false, 0);
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(70u, d.thisWeekSeconds);
}

TEST(StatsMathCalendar, TodayAndMondayElevenWeeksAgo) {
  int32_t today = TODAY;
  while (StatsMath::weekday(today) != 2) today++;  // Wednesday
  Acc a(true, today);
  const int32_t monday = today - 2;
  const int32_t monday0 = monday - 77;
  a->add(make(at(monday0)), false, 0);
  a->add(make(at(today)), false, 0);
  a->add(make(at(today + 1)), false, 0);  // after today: stays 0
  ScreenDays d;
  ASSERT_TRUE(a->screenDays(d));
  EXPECT_EQ(1, d.calendar[0]);
  EXPECT_EQ(1, d.calendar[77 + 2]);
  EXPECT_EQ(0, d.calendar[77 + 3]);
  EXPECT_EQ(0, d.calendar[83]);
  size_t set = 0;
  for (const uint8_t v : d.calendar) set += v;
  EXPECT_EQ(2u, set);
}

TEST(StatsMathBitmap, TodayIsBitZero) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY)), false, 0);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(TODAY, s.anchorDay);
  EXPECT_EQ(1, s.history[0] & 1);
  EXPECT_EQ(1u, bitCount(s));
}

TEST(StatsMathBitmap, WindowEdges) {
  Acc a(true, TODAY);
  a->add(make(at(TODAY - 729)), false, 0);
  a->add(make(at(TODAY - 730)), false, 0);
  a->add(make(at(TODAY + 1)), false, 0);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(0x02, s.history[91] & 0x02);
  EXPECT_TRUE(bit(s, 729));
  EXPECT_EQ(1u, bitCount(s));
  // Totals and tod/dow still take the out-of-window sessions.
  EXPECT_EQ(3u, a->totals().sessions);
}

TEST(StatsMathBitmap, NoClockAnchorIsNewestDatedDay) {
  Acc a(false, NO_DAY);
  a->add(make(at(100)), false, 0);
  a->add(make(at(98)), false, 0);  // older, added after a newer one
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(100, s.anchorDay);
  EXPECT_TRUE(bit(s, 0));
  EXPECT_FALSE(bit(s, 1));
  EXPECT_TRUE(bit(s, 2));
  EXPECT_EQ(2u, bitCount(s));
}

TEST(StatsMathBitmap, JumpForwardClearsStaleBits) {
  Acc a(false, NO_DAY);
  a->add(make(at(100)), false, 0);
  a->add(make(at(100 + 730)), false, 0);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(830, s.anchorDay);
  EXPECT_TRUE(bit(s, 0));
  EXPECT_EQ(1u, bitCount(s));
}

TEST(StatsMathBitmap, SmallJumpKeepsStillInWindowBits) {
  Acc a(false, NO_DAY);
  a->add(make(at(100)), false, 0);
  a->add(make(at(100 + 729)), false, 0);
  Snapshot s;
  a->snapshot(s);
  EXPECT_TRUE(bit(s, 0));
  EXPECT_TRUE(bit(s, 729));
  EXPECT_EQ(2u, bitCount(s));
}

TEST(StatsMathClockRule, NoChipStillFillsSnapshot) {
  // X4 style: no clock chip, SNTP-dated sessions, today known from SNTP.
  Acc x4(false, TODAY);
  Acc chip(true, TODAY);
  for (Acc* a : {&x4, &chip}) {
    (*a)->add(make(at(TODAY - 1, 8), 100), false, 0);
    (*a)->add(make(at(TODAY, 20), 200), false, 0);
  }
  ScreenDays untouched;
  untouched.todaySeconds = 4242;
  EXPECT_FALSE(x4->screenDays(untouched));
  EXPECT_EQ(4242u, untouched.todaySeconds);

  Snapshot s;
  x4->snapshot(s);
  EXPECT_EQ(100u, s.tod[StatsMath::MORNING]);
  EXPECT_EQ(200u, s.tod[StatsMath::EVENING]);
  EXPECT_TRUE(bit(s, 0));
  EXPECT_TRUE(bit(s, 1));
  EXPECT_EQ(2u, s.streak);

  ScreenDays d;
  ASSERT_TRUE(chip->screenDays(d));
  EXPECT_EQ(100u, d.tod[StatsMath::MORNING]);
  EXPECT_EQ(200u, d.tod[StatsMath::EVENING]);
  for (size_t i = 0; i < 7; i++) EXPECT_EQ(s.dow[i], d.dow[i]);
}

TEST(StatsMathClockRule, PreYear2000SessionsOnlyInTotals) {
  Acc a(true, TODAY);
  a->add(make(1000, 500), false, 0);
  const StatsMath::Totals t = a->totals();
  EXPECT_EQ(1u, t.sessions);
  EXPECT_EQ(500u, t.seconds);
  EXPECT_EQ(1u, t.undatedSessions);
  EXPECT_EQ(0u, t.readingDays);
  EXPECT_EQ(NO_DAY, t.firstDay);
  Snapshot s;
  a->snapshot(s);
  EXPECT_EQ(1u, s.sessions);
  EXPECT_EQ(500u, s.seconds);
  for (const uint32_t v : s.tod) EXPECT_EQ(0u, v);
  for (const uint32_t v : s.dow) EXPECT_EQ(0u, v);
  EXPECT_EQ(0u, bitCount(s));
}
