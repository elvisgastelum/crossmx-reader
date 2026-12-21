// When a silent sync is due, and what a crash in one leaves behind. SilentSync.cpp is the real file.
#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "readingstats/power/SilentSync.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/time/ClockPolicy.h"

namespace {

constexpr int64_t NOW = 1800000000;
constexpr uint32_t NEVER = sleepPolicy::NEVER;
constexpr int64_t THREE_HOURS = 3 * 60 * 60;
constexpr int64_t DUE_AFTER = THREE_HOURS - silentSync::DUE_SLACK_S;

class SilentSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::keepsClock = true;
    silentSync::detail::rtc = silentSync::Record{};
  }
  void TearDown() override { fake::keepsClock = false; }

  static timeSource::Snapshot clock(const bool synced, const int64_t lastSync) {
    timeSource::Snapshot snapshot{};
    snapshot.synced = synced;
    snapshot.lastSync = lastSync;
    return snapshot;
  }

  // The record as a restart finds it. A block comes from a crash in a silent wake, as it does on the device.
  static void arrange(const bool running, const bool blocked) {
    silentSync::detail::rtc = silentSync::Record{};
    silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false);
    if (blocked) silentSync::begin(/*timerWake=*/true, /*crashRestart=*/true);
    if (!running) silentSync::ended();
  }
};

}  // namespace

TEST_F(SilentSyncTest, SecondsSinceAttemptIsTheNewerOfTheAttemptAndTheSync) {
  struct Case {
    const char* name;
    bool attempted;
    int64_t attemptAgo;
    bool synced;
    int64_t syncAgo;
    uint32_t seconds;
  };
  for (const Case& c :
       {Case{"never", false, 0, false, 0, NEVER}, Case{"attempt only", true, 600, false, 0, 600},
        Case{"sync only", false, 0, true, 1200, 1200}, Case{"attempt newer", true, 300, true, 900, 300},
        Case{"sync newer, a screen made it", true, 900, true, 300, 300}, Case{"attempt now", true, 0, false, 0, 0},
        Case{"attempt in the future, clock set back", true, -100, false, 0, NEVER},
        Case{"sync in the future, clock set back", false, 0, true, -100, NEVER},
        Case{"only the sync is in the future", true, 700, true, -100, 700},
        Case{"only the attempt is in the future", true, -100, true, 800, 800}}) {
    SCOPED_TRACE(c.name);
    silentSync::detail::rtc = silentSync::Record{};
    if (c.attempted) silentSync::started(NOW - c.attemptAgo);
    EXPECT_EQ(silentSync::secondsSinceAttempt(clock(c.synced, NOW - c.syncAgo), NOW), c.seconds);
  }
}

TEST_F(SilentSyncTest, TheFirstSyncThatJumpedTheClockByYearsStillCountsFromTheSync) {
  silentSync::started(400);  // the attempt began with a clock near 1970
  silentSync::ended();
  const int64_t afterTheStep = NOW + 60;
  EXPECT_EQ(silentSync::secondsSinceAttempt(clock(true, NOW), afterTheStep), 60u);
  // Without the sync in the record the attempt is decades old: due, and the count saturates below NEVER.
  EXPECT_EQ(silentSync::secondsSinceAttempt(clock(false, 0), afterTheStep), afterTheStep - 400);
  EXPECT_EQ(silentSync::secondsSinceAttempt(clock(false, 0), 5000000000), NEVER - 1);
}

TEST_F(SilentSyncTest, ASyncIsDueFiveMinutesBeforeThreeHours) {
  struct Case {
    uint32_t seconds;
    bool due;
  };
  for (const Case& c : {Case{0, false}, Case{3600, false}, Case{DUE_AFTER - 1, false}, Case{DUE_AFTER, true},
                        Case{THREE_HOURS, true}, Case{NEVER - 1, true}, Case{NEVER, true}}) {
    EXPECT_EQ(silentSync::due(static_cast<uint32_t>(c.seconds)), c.due) << c.seconds;
  }
}

TEST_F(SilentSyncTest, ABlockMeansNeverDue) {
  arrange(/*running=*/false, /*blocked=*/true);
  for (const uint32_t seconds : {uint32_t{0}, static_cast<uint32_t>(THREE_HOURS), NEVER}) {
    EXPECT_FALSE(silentSync::due(seconds)) << seconds;
  }
}

TEST_F(SilentSyncTest, AnAttemptThatFailedWaitsThreeHoursLessTheSlack) {
  silentSync::started(NOW);
  silentSync::ended();  // the join failed
  const timeSource::Snapshot neverSynced = clock(false, 0);
  EXPECT_FALSE(silentSync::due(silentSync::secondsSinceAttempt(neverSynced, NOW + 60)));
  EXPECT_FALSE(silentSync::due(silentSync::secondsSinceAttempt(neverSynced, NOW + DUE_AFTER - 1)));
  EXPECT_TRUE(silentSync::due(silentSync::secondsSinceAttempt(neverSynced, NOW + DUE_AFTER)));
}

TEST_F(SilentSyncTest, ATimerWakeRunsFromItsStartToItsEnd) {
  EXPECT_TRUE(silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false));
  EXPECT_EQ(silentSync::detail::rtc.running, 1);
  silentSync::started(NOW);
  EXPECT_EQ(silentSync::detail::rtc.running, 1);
  EXPECT_EQ(silentSync::detail::rtc.lastAttempt, NOW);
  EXPECT_EQ(silentSync::detail::rtc.attempted, 1);
  silentSync::ended();
  EXPECT_EQ(silentSync::detail::rtc.running, 0);
  EXPECT_EQ(silentSync::detail::rtc.lastAttempt, NOW);
}

TEST_F(SilentSyncTest, ACrashInASilentWakeMakesTheNextStartSilentAndBlocksWifi) {
  struct Case {
    bool timerWake, crashRestart, running, startedBlocked;
    bool silent, blocked;
  };
  const std::vector<Case> table = {
      // timer wake, crash, running, blocked before -> silent start, blocked after
      {false, false, false, false, false, false},
      {false, false, true, false, false, false},
      {false, true, false, false, false, false},
      {false, true, true, false, true, true},
      {true, false, false, false, true, false},
      {true, false, true, false, true, false},
      {true, true, false, false, true, false},
      {true, true, true, false, true, true},
      // the block survives timer wakes and ends at a normal start
      {false, false, false, true, false, false},
      {false, true, false, true, false, false},
      {false, true, true, true, true, true},
      {true, false, false, true, true, true},
      {true, false, true, true, true, true},
      {true, true, false, true, true, true},
      {true, true, true, true, true, true},
  };
  for (const Case& c : table) {
    SCOPED_TRACE(testing::Message() << "timer " << c.timerWake << " crash " << c.crashRestart << " running "
                                    << c.running << " blocked " << c.startedBlocked);
    arrange(c.running, c.startedBlocked);
    EXPECT_EQ(silentSync::begin(c.timerWake, c.crashRestart), c.silent);
    EXPECT_EQ(silentSync::blocked(), c.blocked);
    EXPECT_EQ(silentSync::detail::rtc.running, c.timerWake ? 1 : 0);
  }
}

TEST_F(SilentSyncTest, TheBlockEndsAtANormalWakeAndAtANormalStart) {
  arrange(/*running=*/true, /*blocked=*/false);
  EXPECT_TRUE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true));
  EXPECT_TRUE(silentSync::blocked());
  silentSync::normalWake();  // a press turned that start into a boot
  EXPECT_FALSE(silentSync::blocked());

  arrange(true, false);
  silentSync::begin(false, true);
  EXPECT_TRUE(silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false));
  EXPECT_TRUE(silentSync::blocked()) << "a timer wake keeps it";
  EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/false));
  EXPECT_FALSE(silentSync::blocked());
}

TEST_F(SilentSyncTest, ASecondRestartAfterACrashDoesNotLoop) {
  silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false);
  EXPECT_TRUE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true));
  EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true));
}

TEST_F(SilentSyncTest, MemoryThatIsNotARecordReadsAsNoRecord) {
  for (const int fill : {0xFF, 0xA5, 0x01}) {
    SCOPED_TRACE(fill);
    std::memset(&silentSync::detail::rtc, fill, sizeof(silentSync::Record));
    EXPECT_FALSE(silentSync::blocked());
    EXPECT_EQ(silentSync::secondsSinceAttempt(clock(false, 0), NOW), NEVER);

    std::memset(&silentSync::detail::rtc, fill, sizeof(silentSync::Record));
    EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true)) << "no marker, so no silent start";
    EXPECT_TRUE(silentSync::due(silentSync::secondsSinceAttempt(clock(false, 0), NOW)));
  }
}

TEST_F(SilentSyncTest, TheStartIsDecidedBeforeThePolicyCanAnswer) {
  silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false);
  fake::keepsClock = false;  // the board is not known yet
  EXPECT_TRUE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true));
  fake::keepsClock = true;
  EXPECT_TRUE(silentSync::blocked());
}

TEST_F(SilentSyncTest, AWakeThatFindsThePolicyOffStillClearsTheMarker) {
  for (const auto end : {&silentSync::ended, &silentSync::normalWake}) {
    silentSync::begin(/*timerWake=*/true, /*crashRestart=*/false);
    fake::keepsClock = false;
    end();
    EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true)) << "an ordinary crash later";
    fake::keepsClock = true;
  }
}

TEST_F(SilentSyncTest, WithThePolicyOffNothingIsWrittenAndNoStartIsSilent) {
  for (const int fill : {0, 0xA5}) {
    std::memset(&silentSync::detail::rtc, fill, sizeof(silentSync::Record));
    std::vector<uint8_t> before(sizeof(silentSync::Record));
    std::memcpy(before.data(), &silentSync::detail::rtc, before.size());
    fake::keepsClock = false;

    EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/true));
    EXPECT_FALSE(silentSync::begin(/*timerWake=*/false, /*crashRestart=*/false));
    silentSync::normalWake();
    silentSync::started(NOW);
    silentSync::ended();
    EXPECT_FALSE(silentSync::blocked());
    EXPECT_EQ(silentSync::secondsSinceAttempt(clock(true, NOW - 5), NOW), NEVER);
    EXPECT_EQ(std::memcmp(before.data(), &silentSync::detail::rtc, before.size()), 0);
    fake::keepsClock = true;
  }
}
