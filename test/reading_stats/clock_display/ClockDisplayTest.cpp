// The one predicate and formatter behind the status bar clock, the header clock and the Library header date.
#include <HalClock.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>

#include "ClockPolicy.h"
#include "ManualClock.h"
#include "TimeSource.h"
#include "TimeState.h"
#include "readingstats/ClockDisplay.h"

namespace {
constexpr int64_t JAN_15_2027_0800_UTC = 1800000000;
constexpr int64_t JAN_15_2027_1200_UTC = JAN_15_2027_0800_UTC + 4 * 3600;
constexpr int64_t CHIP_UNSET = 946684800;  // an unset chip answers 2000-01-01

using timeState::State;

void powerLoss() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::begin();
}

class ClockDisplayTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_random::next = 0xABCD1234;
    fake::now = 0;
    fake::rawTime = 400;  // never synced: time() counts from near 0
    fake::chipNow = 0;
    fake::chipPresent = false;
    fake::chipDisplayCalls = 0;
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    fake::keepsClock = false;
    setenv("TZ", "UTC0", 1);
    tzset();
    powerLoss();
  }

  void TearDown() override { fake::keepsClock = false; }

  // SNTP set the clock at `sync`; the clock kept running and now reads sync + after.
  static void syncedThenWait(int64_t sync, int64_t after) {
    sntpSet(sync);
    fake::rawTime = sync + after;
    fake::now = fake::rawTime;
  }

  // The battery was cut: the restored last-known time, JAN_15_2027_0800_UTC.
  static void batteryCut() {
    fake::now = JAN_15_2027_0800_UTC - 100;
    fake::rawTime = JAN_15_2027_0800_UTC;
  }

  static void manualSet(int64_t utc) {
    uint32_t generation = 0;
    ASSERT_EQ(manualClock::store(utc, generation), manualClock::Set::SET);
  }

  // SNTP set the clock this power-on.
  static void sntpSet(int64_t utc) {
    fake::now = utc;
    fake::rawTime = utc;
    timeSource::recordStep(400, utc);
  }
};
}  // namespace

TEST(ClockDisplayPredicateTest, NoChipShowsTheHourOnlyForATimeGivenThisPowerOn) {
  EXPECT_TRUE(clockDisplay::shouldShowTime(false, timeState::Info{State::Trusted, 1}));
  EXPECT_TRUE(clockDisplay::shouldShowTime(false, timeState::Info{State::Estimated, 1, true}));  // manual set
  EXPECT_FALSE(clockDisplay::shouldShowTime(false, timeState::Info{State::Estimated, 1}));       // restored floor
  EXPECT_FALSE(clockDisplay::shouldShowTime(false, timeState::Info{State::NeverSynced, 0}));
}

TEST(ClockDisplayPredicateTest, NoChipShowsTheDateWhileTrustedOrEstimated) {
  EXPECT_TRUE(clockDisplay::shouldShowDate(false, State::Trusted));
  EXPECT_TRUE(clockDisplay::shouldShowDate(false, State::Estimated));
  EXPECT_FALSE(clockDisplay::shouldShowDate(false, State::NeverSynced));
}

TEST(ClockDisplayPredicateTest, NoChipShowsTheHourAndTheDateWhileDrifting) {
  EXPECT_TRUE(clockDisplay::shouldShowTime(false, timeState::Info{State::Drifting, 1}));
  EXPECT_TRUE(clockDisplay::shouldShowDate(false, State::Drifting));
}

TEST(ClockDisplayPredicateTest, ChipBoardIsShownInEveryState) {
  for (const State state : {State::Trusted, State::Estimated, State::NeverSynced}) {
    EXPECT_TRUE(clockDisplay::shouldShowTime(true, timeState::Info{state, 0}));
    EXPECT_TRUE(clockDisplay::shouldShowDate(true, state));
  }
}

TEST_F(ClockDisplayTest, NeverSyncedNoChipIsHiddenAndWritesNothing) {
  EXPECT_FALSE(clockDisplay::shown());
  char buf[12] = "untouched";
  EXPECT_FALSE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "untouched");
  struct tm tm{};
  EXPECT_FALSE(clockDisplay::localTime(tm));
}

// An X4 on battery is powered off in sleep: the wake restores the last-known time, which may be hours old.
TEST_F(ClockDisplayTest, EstimatedNoChipHidesTheHourAndKeepsTheDate) {
  fake::now = JAN_15_2027_0800_UTC - 100;  // the restored floor: a last-known time
  fake::rawTime = JAN_15_2027_0800_UTC;
  ASSERT_EQ(timeState::now().state, State::Estimated);
  EXPECT_FALSE(clockDisplay::shown());
  char buf[12] = "untouched";
  EXPECT_FALSE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "untouched");
  EXPECT_TRUE(clockDisplay::dateShown());
  struct tm tm{};
  ASSERT_TRUE(clockDisplay::localTime(tm));
  EXPECT_EQ(tm.tm_year + 1900, 2027);
  EXPECT_EQ(tm.tm_mon + 1, 1);
  EXPECT_EQ(tm.tm_mday, 15);
}

// The span survives deep sleep and a restart, so a time SNTP gave this power-on keeps the hour shown.
TEST_F(ClockDisplayTest, HourStaysShownAcrossAWakeInTheSamePowerOn) {
  sntpSet(JAN_15_2027_0800_UTC);
  timeSource::begin();  // a deep-sleep wake: the record is kept
  EXPECT_TRUE(clockDisplay::shown());
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "08:00");
}

TEST_F(ClockDisplayTest, HourHidesAfterAPowerLoss) {
  sntpSet(JAN_15_2027_0800_UTC);
  powerLoss();
  ASSERT_EQ(timeState::now().state, State::Estimated);
  EXPECT_FALSE(clockDisplay::shown());
  EXPECT_TRUE(clockDisplay::dateShown());
}

TEST_F(ClockDisplayTest, TrustedNoChipFormatsBothClockFormats) {
  sntpSet(JAN_15_2027_0800_UTC);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "08:00");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "8:00 AM");
  fake::rawTime = JAN_15_2027_0800_UTC + 5 * 3600 + 7 * 60;  // 13:07
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "1:07 PM");
}

TEST_F(ClockDisplayTest, UsesTheTimezoneRule) {
  sntpSet(JAN_15_2027_0800_UTC);
  setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1);
  tzset();
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "03:00");
  struct tm tm{};
  ASSERT_TRUE(clockDisplay::localTime(tm));
  EXPECT_EQ(tm.tm_year + 1900, 2027);
  EXPECT_EQ(tm.tm_mon + 1, 1);
  EXPECT_EQ(tm.tm_mday, 15);
}

TEST_F(ClockDisplayTest, FollowsRawTimeAfterABackwardSntpStep) {
  sntpSet(JAN_15_2027_0800_UTC + 3600);  // 09:00; the floor now holds this
  // A second SNTP step moves the clock back an hour. The floor stays at 09:00.
  timeSource::recordStep(JAN_15_2027_0800_UTC + 3600, JAN_15_2027_0800_UTC);
  fake::rawTime = JAN_15_2027_0800_UTC;
  fake::now = JAN_15_2027_0800_UTC + 3600;
  ASSERT_EQ(timeState::now().state, State::Trusted);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "08:00");
}

TEST_F(ClockDisplayTest, ShortBufferFails) {
  sntpSet(JAN_15_2027_0800_UTC);
  char buf[6];
  EXPECT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_FALSE(clockDisplay::formatTime(buf, sizeof(buf), true));
}

TEST_F(ClockDisplayTest, NoChipNeverTouchesTheChipDisplayCalls) {
  sntpSet(JAN_15_2027_0800_UTC);
  char buf[12];
  struct tm tm{};
  clockDisplay::formatTime(buf, sizeof(buf), false);
  clockDisplay::localTime(tm);
  EXPECT_EQ(fake::chipDisplayCalls, 0);
}

TEST_F(ClockDisplayTest, ChipBoardKeepsTheChipPath) {
  fake::chipPresent = true;
  fake::chipNow = JAN_15_2027_0800_UTC;
  fake::rawTime = JAN_15_2027_0800_UTC + 999;  // time() is not what the chip board shows
  fake::now = JAN_15_2027_0800_UTC + 999;
  EXPECT_TRUE(clockDisplay::shown());
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "CHIP");
  struct tm tm{};
  ASSERT_TRUE(clockDisplay::localTime(tm));
  EXPECT_EQ(tm.tm_min, 0);
  EXPECT_EQ(fake::chipDisplayCalls, 2);
}

TEST_F(ClockDisplayTest, ChipBoardWithAnUnsetChipStaysShownThroughTheChip) {
  fake::chipPresent = true;
  fake::chipNow = CHIP_UNSET;
  EXPECT_TRUE(clockDisplay::shown());
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "CHIP");
}

// The chip reads a wrong time, set by hand and checked against network time; the chip write is still due.
TEST_F(ClockDisplayTest, ChipBoardWithACheckedRecordShowsNetworkTimeNotTheChip) {
  fake::chipPresent = true;
  fake::chipNow = JAN_15_2027_0800_UTC - 3 * 3600;  // 05:00, wrong
  fake::now = fake::chipNow;
  fake::rawTime = fake::chipNow;
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(JAN_15_2027_0800_UTC - 30, generation), manualClock::Set::SET);
  sntpSet(JAN_15_2027_0800_UTC);
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  ASSERT_TRUE(manualClock::chipWriteDue());

  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "08:00");
  struct tm tm{};
  ASSERT_TRUE(clockDisplay::localTime(tm));
  EXPECT_EQ(tm.tm_hour, 8);
  EXPECT_EQ(fake::chipDisplayCalls, 0);

  manualClock::chipWritten();  // the chip is right now
  fake::chipNow = JAN_15_2027_0800_UTC;
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "CHIP");
}

// Policy on: the hour is marked by how far the time can be believed.
TEST(ClockDisplayMarkTest, HourMarkFollowsTheTimeStateWhenTheClockIsKept) {
  using clockDisplay::HourMark;
  const auto mark = [](bool keeps, State state, bool manual = false) {
    return clockDisplay::hourMark(keeps, timeState::Info{state, 1, manual});
  };
  EXPECT_EQ(mark(true, State::Trusted), HourMark::None);
  EXPECT_EQ(mark(true, State::Drifting), HourMark::About);
  EXPECT_EQ(mark(true, State::Estimated, true), HourMark::About);
  EXPECT_EQ(mark(true, State::Estimated), HourMark::Unknown);
  EXPECT_EQ(mark(true, State::NeverSynced), HourMark::None);
  for (const State state : {State::Trusted, State::Drifting, State::Estimated, State::NeverSynced}) {
    EXPECT_EQ(mark(false, state), HourMark::None);
    EXPECT_EQ(mark(false, state, true), HourMark::None);
  }
}

TEST(ClockDisplayMarkTest, AfterCutIsAnEstimateNobodySetByHandAndOnlyWhenTheClockIsKept) {
  EXPECT_TRUE(clockDisplay::afterCut(true, timeState::Info{State::Estimated, 1}));
  EXPECT_FALSE(clockDisplay::afterCut(true, timeState::Info{State::Estimated, 1, true}));
  EXPECT_FALSE(clockDisplay::afterCut(true, timeState::Info{State::Trusted, 1}));
  EXPECT_FALSE(clockDisplay::afterCut(true, timeState::Info{State::Drifting, 1}));
  EXPECT_FALSE(clockDisplay::afterCut(true, timeState::Info{State::NeverSynced, 0}));
  EXPECT_FALSE(clockDisplay::afterCut(false, timeState::Info{State::Estimated, 1}));
}

TEST(ClockDisplayMarkTest, ShouldShowTimeShowsTheCutHourOnlyWhenTheClockIsKept) {
  const timeState::Info cut{State::Estimated, 1};
  EXPECT_FALSE(clockDisplay::shouldShowTime(false, cut));
  EXPECT_FALSE(clockDisplay::shouldShowTime(false, cut, false));
  EXPECT_TRUE(clockDisplay::shouldShowTime(false, cut, true));
  EXPECT_FALSE(clockDisplay::shouldShowTime(false, timeState::Info{State::NeverSynced, 0}, true));
  EXPECT_TRUE(clockDisplay::shouldShowTime(false, timeState::Info{State::Drifting, 1}, true));
}

static_assert(clockDisplay::TEXT_SIZE == 10, "the longest hour text is \"~12:00 PM\"");

TEST_F(ClockDisplayTest, PolicyOnTrustedIsPlain) {
  fake::keepsClock = true;
  syncedThenWait(JAN_15_2027_0800_UTC, 5 * 3600);  // 13:00
  ASSERT_EQ(timeState::now().state, State::Trusted);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "13:00");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "1:00 PM");
  EXPECT_TRUE(clockDisplay::shown());
  EXPECT_TRUE(clockDisplay::dateShown());
  EXPECT_FALSE(clockDisplay::dateAfterCut());
}

TEST_F(ClockDisplayTest, PolicyOnDriftingGetsATilde) {
  fake::keepsClock = true;
  syncedThenWait(JAN_15_2027_0800_UTC, 6 * 3600);  // exactly TRUST_S after the sync: 14:00
  ASSERT_EQ(timeState::now().state, State::Drifting);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "~14:00");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "~2:00 PM");
  EXPECT_TRUE(clockDisplay::shown());
  EXPECT_TRUE(clockDisplay::dateShown());
  EXPECT_FALSE(clockDisplay::dateAfterCut());
}

TEST_F(ClockDisplayTest, PolicyOnSixHoursMinusASecondIsStillPlain) {
  fake::keepsClock = true;
  syncedThenWait(JAN_15_2027_0800_UTC, 6 * 3600 - 1);
  ASSERT_EQ(timeState::now().state, State::Trusted);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "13:59");
}

TEST_F(ClockDisplayTest, PolicyOnManualTimeGetsATilde) {
  fake::keepsClock = true;
  manualSet(JAN_15_2027_0800_UTC);
  ASSERT_TRUE(timeState::now().manual);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "~08:00");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "~8:00 AM");
  EXPECT_TRUE(clockDisplay::shown());
  EXPECT_FALSE(clockDisplay::dateAfterCut());  // set by hand: the date is not marked
}

TEST_F(ClockDisplayTest, PolicyOnAfterACutTheHourIsUnknownAndTheDateIsMarked) {
  fake::keepsClock = true;
  batteryCut();
  ASSERT_EQ(timeState::now().state, State::Estimated);
  ASSERT_FALSE(timeState::now().manual);
  EXPECT_TRUE(clockDisplay::shown());
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "--:--");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "--:--");
  EXPECT_TRUE(clockDisplay::dateShown());
  EXPECT_TRUE(clockDisplay::dateAfterCut());
  char small[6];
  EXPECT_TRUE(clockDisplay::formatTime(small, sizeof(small), true));  // "--:--" needs 6 either way
  EXPECT_STREQ(small, "--:--");
  char tiny[5] = "keep";
  EXPECT_FALSE(clockDisplay::formatTime(tiny, sizeof(tiny), false));
  EXPECT_STREQ(tiny, "keep");
}

TEST_F(ClockDisplayTest, PolicyOnNeverSyncedShowsNothing) {
  fake::keepsClock = true;
  EXPECT_FALSE(clockDisplay::shown());
  EXPECT_FALSE(clockDisplay::dateShown());
  EXPECT_FALSE(clockDisplay::dateAfterCut());
  char buf[12] = "untouched";
  EXPECT_FALSE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_FALSE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "untouched");
}

// Policy off: the same scenarios give what they gave before the marks.
TEST_F(ClockDisplayTest, PolicyOffKeepsTodaysTexts) {
  char buf[12] = "untouched";
  batteryCut();
  EXPECT_FALSE(clockDisplay::shown());
  EXPECT_FALSE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "untouched");
  EXPECT_TRUE(clockDisplay::dateShown());
  EXPECT_FALSE(clockDisplay::dateAfterCut());

  powerLoss();
  syncedThenWait(JAN_15_2027_0800_UTC, 7 * 3600);  // drifting age, but the policy is off
  ASSERT_EQ(timeState::now().state, State::Trusted);
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "15:00");
  EXPECT_FALSE(clockDisplay::dateAfterCut());

  powerLoss();
  manualSet(JAN_15_2027_0800_UTC);
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "08:00");
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), true));
  EXPECT_STREQ(buf, "8:00 AM");
  EXPECT_FALSE(clockDisplay::dateAfterCut());
}

TEST_F(ClockDisplayTest, PolicyOnChipBoardStaysTheChipTextUnmarked) {
  fake::keepsClock = true;
  fake::chipPresent = true;
  fake::chipNow = JAN_15_2027_0800_UTC;
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "CHIP");
  EXPECT_FALSE(clockDisplay::dateAfterCut());  // the date is read from the chip
}

TEST_F(ClockDisplayTest, PolicyOnChipBoardWithAManualTimeGetsATilde) {
  fake::keepsClock = true;
  fake::chipPresent = true;
  fake::chipNow = JAN_15_2027_0800_UTC - 3 * 3600;
  fake::now = fake::chipNow;
  fake::rawTime = fake::chipNow;
  manualSet(JAN_15_2027_0800_UTC);
  ASSERT_TRUE(timeState::now().manual);
  char buf[12];
  ASSERT_TRUE(clockDisplay::formatTime(buf, sizeof(buf), false));
  EXPECT_STREQ(buf, "~08:00");
}

// The longest text, "~12:00 PM", fits TEXT_SIZE exactly; one byte less fails without writing.
TEST_F(ClockDisplayTest, TextSizeHoldsTheLongestHourText) {
  fake::keepsClock = true;
  syncedThenWait(JAN_15_2027_1200_UTC - 7 * 3600, 7 * 3600);  // noon, 7 h after the sync
  ASSERT_EQ(timeState::now().state, State::Drifting);
  char buf[clockDisplay::TEXT_SIZE + 1];
  buf[clockDisplay::TEXT_SIZE] = 'G';
  ASSERT_TRUE(clockDisplay::formatTime(buf, clockDisplay::TEXT_SIZE, true));
  EXPECT_STREQ(buf, "~12:00 PM");
  EXPECT_EQ(buf[clockDisplay::TEXT_SIZE], 'G');

  char small[clockDisplay::TEXT_SIZE - 1] = "keep";
  EXPECT_FALSE(clockDisplay::formatTime(small, sizeof(small), true));
  EXPECT_STREQ(small, "keep");

  char h24[7];  // "~12:00" and its NUL
  ASSERT_TRUE(clockDisplay::formatTime(h24, sizeof(h24), false));
  EXPECT_STREQ(h24, "~12:00");
  char h24Small[6] = "keep";
  EXPECT_FALSE(clockDisplay::formatTime(h24Small, sizeof(h24Small), false));
  EXPECT_STREQ(h24Small, "keep");
}
