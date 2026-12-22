#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "AllDevicesActivity.h"
#include "EpdFont.h"
#include "StatsCache.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"

// Which items the All Devices screen shows for each state and cache shape, through
// fillAllDevices() and the real I18n strings. Cached sections are in-memory structs.

namespace {

using namespace readingstats;
using StatsPull::State;

constexpr int32_t kToday = 9847;     // 2026-12-17, a Thursday
constexpr int32_t kOtherDay = 9840;  // 2026-12-10

// Unix time of a day number at noon UTC.
constexpr uint32_t noonOf(const int32_t day) {
  return static_cast<uint32_t>(946684800u + static_cast<uint32_t>(day) * 86400u + 43200u);
}

// Records what the screen adds, in order. Same calls as PagedStatsView.
struct RecordingView {
  struct Item {
    std::string kind;
    std::string label;
    std::string value;
  };
  std::vector<Item> items;
  std::string state;

  bool addRow(const char* label, const char* value) {
    items.push_back({"row", label, value});
    return true;
  }
  bool addHeading(const char* text) {
    items.push_back({"heading", text, ""});
    return true;
  }
  bool addNote(const char* text) {
    items.push_back({"note", text, ""});
    return true;
  }
  void setStateMessage(const char* message) { state = message ? message : ""; }

  std::vector<std::string> labels() const {
    std::vector<std::string> out;
    for (const Item& item : items) out.push_back(item.label);
    return out;
  }
  std::string value(const char* label) const {
    for (const Item& item : items) {
      if (item.kind == "row" && item.label == label) return item.value;
    }
    return "<missing>";
  }
  size_t count(const std::string& kind) const {
    size_t n = 0;
    for (const Item& item : items) n += item.kind == kind ? 1 : 0;
    return n;
  }
};

void setDevice(statsParsers::Device& device, const char* id, const char* name, const uint32_t updatedAt) {
  snprintf(device.id, sizeof(device.id), "%s", id);
  snprintf(device.name, sizeof(device.name), "%s", name);
  device.updatedAt = updatedAt;
}

statsParsers::Summary sampleSummary() {
  statsParsers::Summary s = {};
  s.seconds = 120 * 3600 + 5 * 60;
  s.sessions = 412;
  s.pages = 18250;
  s.devicesTotal = 2;
  s.deviceCount = 2;
  setDevice(s.devices[0], "AAAA1111", "Kindle Fire", noonOf(kOtherDay));
  setDevice(s.devices[1], "bbbb2222", "X4 Pro", noonOf(kToday));
  return s;
}

statsParsers::Overview sampleOverview() {
  statsParsers::Overview o = {};
  o.anchorDay = kToday;
  o.todaySeconds = 58 * 60;
  o.weekSeconds = 4 * 3600 + 10 * 60;
  o.currentStreak = 9;
  o.longestStreak = 21;
  o.readingDays = 133;
  return o;
}

// 3 finished books: at 98% in 2026, at 100% in 2025, at 40% with a server finish in 2024. One open at 97%.
statsParsers::Activity sampleActivity() {
  statsParsers::Activity a = {};
  a.bookCount = 4;
  a.booksTotal = 4;
  a.books[0].percentageBp = StatsMath::FINISHED_BP;
  a.books[0].finishedAt = noonOf(kToday);
  a.books[1].percentageBp = StatsMath::PROGRESS_FULL_BP;
  a.books[1].finishedAt = noonOf(9400);  // 2025
  a.books[2].percentageBp = 4000;
  a.books[2].finishedAt = noonOf(9000);
  a.books[3].percentageBp = 9700;
  return a;
}

class AllDevicesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    setenv("TZ", "UTC", 1);
    tzset();
    I18N.setLanguage(Language::EN);
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  RecordingView fill(const AllDevicesData& data) {
    RecordingView view;
    fillAllDevices(view, data, content);
    return view;
  }

  AllDevicesData okData() {
    AllDevicesData data;
    data.state = State::OK;
    data.syncedAt = noonOf(kToday);
    data.summary = &summary;
    data.overview = &overview;
    data.finished = countFinished(&activity, finished::yearOfDay(kToday));
    data.today = kToday;
    return data;
  }

  statsParsers::Summary summary = sampleSummary();
  statsParsers::Overview overview = sampleOverview();
  statsParsers::Activity activity = sampleActivity();
  AllDevicesContent content;
};

TEST_F(AllDevicesTest, OkWithClockShowsEverySectionInOrder) {
  const RecordingView view = fill(okData());

  EXPECT_EQ("", view.state);
  const std::vector<std::string> expected = {"Synced December 17, 2026 \xc2\xb7 2 devices",
                                             "Not uploaded yet",
                                             "Today",
                                             "This Week",
                                             "Current Streak",
                                             "Longest Streak",
                                             "Totals",
                                             "Total Time",
                                             "Sessions",
                                             "Reading Days",
                                             "Pages Turned",
                                             "Books Finished",
                                             "Finished This Year",
                                             "Devices",
                                             "This Device",
                                             "Other Devices"};
  EXPECT_EQ(expected, view.labels());
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ("note", view.items[1].kind);
  EXPECT_EQ("heading", view.items[6].kind);
  EXPECT_EQ("heading", view.items[13].kind);

  EXPECT_EQ("58m", view.value("Today"));
  EXPECT_EQ("4h 10m", view.value("This Week"));
  EXPECT_EQ("9 days", view.value("Current Streak"));
  EXPECT_EQ("21 days", view.value("Longest Streak"));
  EXPECT_EQ("120h 05m", view.value("Total Time"));
  EXPECT_EQ("412", view.value("Sessions"));
  EXPECT_EQ("133", view.value("Reading Days"));
  EXPECT_EQ("18250", view.value("Pages Turned"));
  EXPECT_EQ("3", view.value("Books Finished"));
  EXPECT_EQ("1", view.value("Finished This Year"));
}

TEST_F(AllDevicesTest, WithoutClockServerDayFiguresStillShow) {
  AllDevicesData data = okData();
  data.today = StatsMath::NO_DAY;
  data.finished = countFinished(&activity, currentYear(data.today, &overview));
  const RecordingView view = fill(data);

  EXPECT_EQ("58m", view.value("Today"));
  EXPECT_EQ("4h 10m", view.value("This Week"));
  EXPECT_EQ("9 days", view.value("Current Streak"));
  EXPECT_EQ("21 days", view.value("Longest Streak"));
  EXPECT_EQ("1", view.value("Finished This Year"));
}

TEST_F(AllDevicesTest, TrustedHasNoDateNote) {
  const RecordingView view = fill(okData());
  for (const auto& item : view.items) {
    EXPECT_NE(tr(STR_RS_ESTIMATED_NOTE), item.label);
    EXPECT_NE(tr(STR_RS_NEVER_SYNCED_NOTE), item.label);
  }
}

TEST_F(AllDevicesTest, EstimatedShowsTheSameFiguresWithTheEstimateNoteFirst) {
  const RecordingView trusted = fill(okData());
  AllDevicesData data = okData();
  data.dateState = timeState::State::Estimated;
  const RecordingView view = fill(data);

  std::vector<std::string> expected = trusted.labels();
  expected.insert(expected.begin(), tr(STR_RS_ESTIMATED_NOTE));
  EXPECT_EQ(expected, view.labels());
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ("58m", view.value("Today"));
  EXPECT_EQ("9 days", view.value("Current Streak"));
}

TEST_F(AllDevicesTest, NeverSyncedShowsTheNoteAndDashesForDayFiguresButKeepsTotals) {
  AllDevicesData data = okData();
  data.dateState = timeState::State::NeverSynced;
  data.today = StatsMath::NO_DAY;
  const RecordingView view = fill(data);

  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ(tr(STR_RS_NEVER_SYNCED_NOTE), view.items[0].label);
  EXPECT_EQ("--", view.value("Today"));
  EXPECT_EQ("--", view.value("This Week"));
  EXPECT_EQ("--", view.value("Current Streak"));
  EXPECT_EQ("21 days", view.value("Longest Streak"));
  EXPECT_EQ("120h 05m", view.value("Total Time"));
  EXPECT_EQ("412", view.value("Sessions"));
}

TEST_F(AllDevicesTest, StaleOverviewShowsDashesForDayFiguresOnly) {
  AllDevicesData data = okData();
  data.today = kToday + 1;
  const RecordingView view = fill(data);

  EXPECT_EQ("--", view.value("Today"));
  EXPECT_EQ("--", view.value("This Week"));
  EXPECT_EQ("--", view.value("Current Streak"));
  EXPECT_EQ("21 days", view.value("Longest Streak"));
  EXPECT_EQ("133", view.value("Reading Days"));
}

TEST_F(AllDevicesTest, StatesWithoutCachedSectionsShowOnlyTheMessage) {
  const struct {
    State state;
    StrId text;
  } cases[] = {
      {State::NOT_SET_UP, StrId::STR_RS_SYNC_NOT_SET_UP},
      {State::NEVER_SYNCED, StrId::STR_RS_NEVER_SYNCED},
      {State::SIGN_IN_FAILED, StrId::STR_RS_SYNC_SIGN_IN_FAILED},
      {State::UNSUPPORTED, StrId::STR_RS_SYNC_UNSUPPORTED},
      {State::FAILED, StrId::STR_RS_NEVER_SYNCED},  // nothing saved to show
      {State::NO_SESSIONS, StrId::STR_RS_NO_SESSIONS},
      {State::OK, StrId::STR_RS_NEVER_SYNCED},
  };
  for (const auto& c : cases) {
    AllDevicesData data;
    data.state = c.state;
    const RecordingView view = fill(data);
    EXPECT_EQ(I18n::getInstance().get(c.text), view.state) << static_cast<int>(c.state);
    EXPECT_TRUE(view.items.empty()) << static_cast<int>(c.state);
  }
}

TEST_F(AllDevicesTest, FailedRefreshWithCachedDataStartsWithTheStateNote) {
  AllDevicesData data = okData();
  data.state = State::FAILED;
  const RecordingView view = fill(data);

  EXPECT_EQ("", view.state);
  ASSERT_GE(view.items.size(), 3u);
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ(tr(STR_RS_SYNC_FAILED), view.items[0].label);
  EXPECT_EQ("note", view.items[1].kind);  // the Synced note
  EXPECT_EQ("note", view.items[2].kind);  // the Uploaded note
  EXPECT_EQ("Today", view.items[3].label);
  EXPECT_EQ("58m", view.value("Today"));
}

TEST_F(AllDevicesTest, OnlyOverviewCachedHidesSummaryFigures) {
  AllDevicesData data = okData();
  data.summary = nullptr;
  const RecordingView view = fill(data);

  const std::vector<std::string> expected = {"Not uploaded yet", "Today",        "This Week",      "Current Streak",
                                             "Longest Streak",   "Totals",       "Total Time",     "Sessions",
                                             "Reading Days",     "Pages Turned", "Books Finished", "Finished This Year",
                                             "Devices",          "This Device",  "Other Devices"};
  EXPECT_EQ(expected, view.labels());
  EXPECT_EQ(1u, view.count("note"));
  EXPECT_EQ(2u, view.count("heading"));
  EXPECT_EQ("--", view.value("Total Time"));
  EXPECT_EQ("--", view.value("Sessions"));
  EXPECT_EQ("--", view.value("Pages Turned"));
  EXPECT_EQ("133", view.value("Reading Days"));
}

TEST_F(AllDevicesTest, OnlySummaryCachedShowsItsStreaksWithoutDayRows) {
  summary.anchorDay = kToday;
  summary.currentStreak = 4;
  summary.streak = 30;
  AllDevicesData data = okData();
  data.overview = nullptr;
  const RecordingView view = fill(data);

  EXPECT_EQ("--", view.value("Reading Days"));
  EXPECT_EQ("<missing>", view.value("Today"));
  EXPECT_EQ("<missing>", view.value("This Week"));
  EXPECT_EQ("4 days", view.value("Current Streak"));
  EXPECT_EQ("30 days", view.value("Longest Streak"));
  EXPECT_EQ("120h 05m", view.value("Total Time"));
  EXPECT_EQ("412", view.value("Sessions"));
  ASSERT_GE(view.items.size(), 5u);
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ("note", view.items[1].kind);
  EXPECT_EQ("Current Streak", view.items[2].label);
  EXPECT_EQ("Totals", view.items[4].label);

  // A summary from another day: the current streak may have ended.
  summary.anchorDay = kToday - 1;
  const RecordingView stale = fill(data);
  EXPECT_EQ("--", stale.value("Current Streak"));
  EXPECT_EQ("30 days", stale.value("Longest Streak"));
}

TEST_F(AllDevicesTest, CountFinishedFollowsTheActivityList) {
  EXPECT_FALSE(countFinished(nullptr, 2026).known);

  statsParsers::Activity cut = activity;
  cut.booksTotal = 40;  // the list was cut at bookCount
  const FinishedCounts cutCounts = countFinished(&cut, 2026);
  EXPECT_FALSE(cutCounts.known);

  const FinishedCounts full = countFinished(&activity, 2026);
  EXPECT_TRUE(full.known);
  EXPECT_TRUE(full.thisYearKnown);
  EXPECT_EQ(3u, full.total);
  EXPECT_EQ(1u, full.thisYear);

  const FinishedCounts older = countFinished(&activity, finished::yearOfDay(9000));
  EXPECT_EQ(3u, older.total);
  EXPECT_EQ(1u, older.thisYear);

  const FinishedCounts noYear = countFinished(&activity, 0);
  EXPECT_TRUE(noYear.known);
  EXPECT_FALSE(noYear.thisYearKnown);
  EXPECT_EQ(3u, noYear.total);
  EXPECT_EQ(0u, noYear.thisYear);
}

TEST_F(AllDevicesTest, UnknownFinishedCountsShowDashes) {
  AllDevicesData data = okData();
  data.finished = countFinished(nullptr, 2026);
  RecordingView view = fill(data);
  EXPECT_EQ("--", view.value("Books Finished"));
  EXPECT_EQ("--", view.value("Finished This Year"));

  data.finished = countFinished(&activity, 0);
  view = fill(data);
  EXPECT_EQ("3", view.value("Books Finished"));
  EXPECT_EQ("--", view.value("Finished This Year"));
}

TEST_F(AllDevicesTest, CurrentYearPrefersTheClockThenTheOverview) {
  EXPECT_EQ(2026, currentYear(kToday, &overview));
  EXPECT_EQ(2026, currentYear(kToday, nullptr));

  statsParsers::Overview other = overview;
  other.anchorDay = 9000;  // an earlier year than the clock's today
  EXPECT_EQ(2026, currentYear(kToday, &other));
  EXPECT_EQ(finished::yearOfDay(9000), currentYear(StatsMath::NO_DAY, &other));
  EXPECT_EQ(2026, currentYear(StatsMath::NO_DAY, &overview));

  EXPECT_EQ(0, currentYear(StatsMath::NO_DAY, nullptr));
  other.anchorDay = StatsMath::NO_DAY;
  EXPECT_EQ(0, currentYear(StatsMath::NO_DAY, &other));
}

TEST_F(AllDevicesTest, ActionFollowsTheStateAndSettingsVisit) {
  using A = AllDevicesAction;
  for (const State precheck : {State::NOT_SET_UP, State::UNSUPPORTED}) {
    EXPECT_EQ(A::OPEN_SYNC_SETTINGS, actionFor(State::OK, precheck, false));
    EXPECT_EQ(A::OPEN_SYNC_SETTINGS, actionFor(State::OK, precheck, true));
  }
  EXPECT_EQ(A::NONE, actionFor(State::NO_SESSIONS, State::NO_SESSIONS, false));
  EXPECT_EQ(A::NONE, actionFor(State::OK, State::NO_SESSIONS, true));

  for (const State shown : {State::SIGN_IN_FAILED, State::UNSUPPORTED}) {
    EXPECT_EQ(A::OPEN_SYNC_SETTINGS, actionFor(shown, State::OK, false));
    EXPECT_EQ(A::REFRESH, actionFor(shown, State::OK, true));
  }
  for (const State shown : {State::FAILED, State::NEVER_SYNCED, State::OK}) {
    EXPECT_EQ(A::REFRESH, actionFor(shown, State::OK, false));
    EXPECT_EQ(A::REFRESH, actionFor(shown, State::OK, true));
  }

  EXPECT_STREQ(tr(STR_RS_ACTION_SYNC), actionLabel(A::REFRESH));
  EXPECT_STREQ(tr(STR_RS_ACTION_OPEN_SYNC_SETTINGS), actionLabel(A::OPEN_SYNC_SETTINGS));
  EXPECT_STREQ("", actionLabel(A::NONE));
}

// PagedStatsView puts a row's value in at most half the content width and the label in
// what is left after a 16 px gap; headings are bold over the full width. Content width: 480 px minus contentSidePadding
// 20 on both sides.
TEST_F(AllDevicesTest, SpanishAndEnglishTextFitsWithoutTruncation) {
  constexpr int kContentWidth = 480 - 2 * 20;
  constexpr int kColumnGap = 16;
  const EpdFont regular(&ubuntu_12_regular);
  const EpdFont bold(&ubuntu_12_bold);
  const auto width = [](const EpdFont& font, const std::string& text) {
    int w = 0, h = 0;
    font.getTextDimensions(text.c_str(), &w, &h);
    return w;
  };

  summary.seconds = 9999u * 3600u + 59u * 60u;
  summary.sessions = 99999;
  summary.pages = 999999;
  overview.todaySeconds = 23 * 3600 + 59 * 60;
  overview.weekSeconds = 99 * 3600 + 59 * 60;
  overview.currentStreak = 99999;
  overview.longestStreak = 99999;
  overview.readingDays = 99999;
  AllDevicesData data = okData();
  data.finished.total = 9999;
  data.finished.thisYear = 9999;

  for (const Language language : {Language::ES, Language::EN}) {
    I18N.setLanguage(language);
    for (const State state : {State::OK, State::FAILED}) {
      data.state = state;
      const RecordingView view = fill(data);
      ASSERT_FALSE(view.items.empty());
      for (const auto& item : view.items) {
        if (item.kind == "row") {
          const int valueWidth = width(regular, item.value);
          EXPECT_LE(valueWidth, kContentWidth / 2) << item.value;
          EXPECT_LE(width(regular, item.label), kContentWidth - valueWidth - kColumnGap)
              << item.label << " | " << item.value;
        } else if (item.kind == "heading") {
          EXPECT_LE(width(bold, item.label), kContentWidth) << item.label;
        }  // Notes are wrapped paragraphs, so they have no width limit.
      }
      EXPECT_NE("<missing>", view.value(tr(STR_RS_OTHER_DEVICES)));
    }
  }
}

// Unix time of a day number at the given local-time seconds into the day (TZ is UTC).
constexpr uint32_t at(const int32_t day, const uint32_t secondsIntoDay) {
  return static_cast<uint32_t>(946684800u + static_cast<uint32_t>(day) * 86400u + secondsIntoDay);
}

UploadState::LastUpload uploaded(const uint32_t when) { return {UploadState::Result::UPLOADED, when}; }

TEST_F(AllDevicesTest, UploadStatusTextFollowsTheResult) {
  char out[96];
  formatUploadStatus(out, sizeof(out), {}, false);
  EXPECT_STREQ("Not uploaded yet", out);
  formatUploadStatus(out, sizeof(out), {UploadState::Result::FAILED, at(kToday, 100)}, false);
  EXPECT_STREQ("Upload failed", out);

  formatUploadStatus(out, sizeof(out), uploaded(at(kToday, 17 * 3600 + 7 * 60)), false);
  EXPECT_STREQ("Uploaded December 17, 2026, 17:07", out);
  formatUploadStatus(out, sizeof(out), uploaded(at(kToday, 17 * 3600 + 7 * 60)), true);
  EXPECT_STREQ("Uploaded December 17, 2026, 5:07 PM", out);
}

TEST_F(AllDevicesTest, UploadStatusTwelveHourClockHandlesMidnightAndNoon) {
  char out[96];
  formatUploadStatus(out, sizeof(out), uploaded(at(kToday, 30 * 60)), true);
  EXPECT_STREQ("Uploaded December 17, 2026, 12:30 AM", out);
  formatUploadStatus(out, sizeof(out), uploaded(at(kToday, 12 * 3600)), true);
  EXPECT_STREQ("Uploaded December 17, 2026, 12:00 PM", out);
  formatUploadStatus(out, sizeof(out), uploaded(at(kToday, 30 * 60)), false);
  EXPECT_STREQ("Uploaded December 17, 2026, 00:30", out);
}

TEST_F(AllDevicesTest, UploadStatusWithoutClockShowsDashes) {
  char out[96];
  formatUploadStatus(out, sizeof(out), uploaded(0), false);
  EXPECT_STREQ("Uploaded --", out);
}

TEST_F(AllDevicesTest, UploadedNoteFollowsTheSyncedNote) {
  AllDevicesData data = okData();
  data.lastUpload = uploaded(at(kToday, 8 * 3600));
  const RecordingView view = fill(data);
  ASSERT_GE(view.items.size(), 3u);
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ("note", view.items[1].kind);
  EXPECT_EQ("Uploaded December 17, 2026, 08:00", view.items[1].label);
  EXPECT_EQ("Today", view.items[2].label);

  data.lastUpload = {UploadState::Result::FAILED, 0};
  EXPECT_EQ("Upload failed", fill(data).items[1].label);
}

TEST_F(AllDevicesTest, OneDeviceUsesTheSingularSyncedNote) {
  summary.devicesTotal = 1;
  summary.deviceCount = 1;
  const RecordingView view = fill(okData());
  EXPECT_EQ("Synced December 17, 2026 \xc2\xb7 1 device", view.items[0].label);
}

class AllDevicesSourceTest : public AllDevicesTest {
 protected:
  AllDevicesSourceTest() {
    source.scope = StatsSource::Scope::ALL_DEVICES;
    source.seconds = 50u * 3600u;
    source.sessions = 77;
    source.pages = 999;
    source.readingDays = 44;
    source.hasDays = true;
    source.days.todaySeconds = 10 * 60;
    source.days.thisWeekSeconds = 2 * 3600 + 5 * 60;
    source.days.currentStreak = 3;
    source.days.longestStreak = 15;
  }
  AllDevicesData sourceData() {
    AllDevicesData data = okData();
    data.source = &source;
    return data;
  }
  StatsSource::View source;
};

TEST_F(AllDevicesSourceTest, AllDevicesSourceReplacesDayRowsAndTotals) {
  const RecordingView view = fill(sourceData());

  EXPECT_EQ("10m", view.value("Today"));
  EXPECT_EQ("2h 05m", view.value("This Week"));
  EXPECT_EQ("3 days", view.value("Current Streak"));
  EXPECT_EQ("15 days", view.value("Longest Streak"));
  EXPECT_EQ("50h 00m", view.value("Total Time"));
  EXPECT_EQ("77", view.value("Sessions"));
  EXPECT_EQ("44", view.value("Reading Days"));
  EXPECT_EQ("999", view.value("Pages Turned"));
  // Not from the source: finished books and the device list.
  EXPECT_EQ("3", view.value("Books Finished"));
  EXPECT_EQ("--", view.value("This Device"));
  EXPECT_EQ("--", view.value("Other Devices"));
}

TEST_F(AllDevicesSourceTest, SourceDayRowsHaveNoStaleDashes) {
  AllDevicesData data = sourceData();
  data.today = kToday + 1;  // the server overview is a day old
  const RecordingView view = fill(data);
  EXPECT_EQ("10m", view.value("Today"));
  EXPECT_EQ("3 days", view.value("Current Streak"));
}

TEST_F(AllDevicesSourceTest, SourceWithoutPagesShowsADash) {
  source.pages = 0;
  EXPECT_EQ("--", fill(sourceData()).value("Pages Turned"));
}

TEST_F(AllDevicesSourceTest, ThisDeviceSourceFallsBackToServerFigures) {
  source.scope = StatsSource::Scope::THIS_DEVICE;
  const RecordingView view = fill(sourceData());
  const RecordingView server = fill(okData());
  EXPECT_EQ(server.labels(), view.labels());
  for (const char* label : {"Today", "This Week", "Current Streak", "Longest Streak", "Total Time", "Sessions",
                            "Reading Days", "Pages Turned"}) {
    EXPECT_EQ(server.value(label), view.value(label)) << label;
  }
  EXPECT_EQ("120h 05m", view.value("Total Time"));
}

TEST_F(AllDevicesSourceTest, SourceWithoutDaysKeepsOverviewDayRowsAndSourceTotals) {
  source.hasDays = false;
  const RecordingView view = fill(sourceData());
  EXPECT_EQ("58m", view.value("Today"));
  EXPECT_EQ("4h 10m", view.value("This Week"));
  EXPECT_EQ("9 days", view.value("Current Streak"));
  EXPECT_EQ("21 days", view.value("Longest Streak"));
  EXPECT_EQ("50h 00m", view.value("Total Time"));
  EXPECT_EQ("77", view.value("Sessions"));
  EXPECT_EQ("44", view.value("Reading Days"));
}

TEST_F(AllDevicesSourceTest, SourceTotalTimeIsClampedToTheDurationRange) {
  source.seconds = uint64_t{UINT32_MAX} * 4;
  const RecordingView view = fill(sourceData());
  char expected[PagedStatsView::kValueBytes];
  DateFormat::formatDuration(expected, sizeof(expected), UINT32_MAX);
  EXPECT_EQ(expected, view.value("Total Time"));
}

TEST_F(AllDevicesSourceTest, WorstCaseContentFitsTheView) {
  AllDevicesData data = sourceData();
  data.state = State::FAILED;
  const RecordingView view = fill(data);
  // 3 notes, 4 day rows, heading + 6 totals, heading + 2 devices.
  EXPECT_EQ(3u + 4u + 7u + 3u, view.items.size());
  EXPECT_LE(view.items.size(), static_cast<size_t>(PagedStatsView::kMaxItems));
}

TEST_F(AllDevicesSourceTest, DevicesSectionShowsThisAndOtherDevices) {
  AllDevicesData data = sourceData();
  data.hasThisDevice = true;
  data.thisDeviceSeconds = 20u * 3600u;
  source.otherDevices = 2;
  RecordingView view = fill(data);
  const std::vector<std::string> labels = view.labels();
  ASSERT_GE(labels.size(), 3u);
  const std::vector<std::string> tail(labels.end() - 3, labels.end());
  EXPECT_EQ((std::vector<std::string>{"Devices", "This Device", "Other Devices"}), tail);
  EXPECT_EQ("heading", view.items[view.items.size() - 3].kind);
  EXPECT_EQ("20h 00m", view.value("This Device"));
  EXPECT_EQ("30h 00m", view.value("Other Devices"));

  // Local seconds above the merged total never underflow.
  data.thisDeviceSeconds = 60u * 3600u;
  EXPECT_EQ("0m", fill(data).value("Other Devices"));
}

TEST_F(AllDevicesSourceTest, DevicesSectionShowsDashesWithoutData) {
  AllDevicesData data = sourceData();
  source.otherDevices = 2;
  // No local summary loaded.
  RecordingView view = fill(data);
  EXPECT_EQ("--", view.value("This Device"));

  data.hasThisDevice = true;
  data.thisDeviceSeconds = 3600;
  source.otherDevices = 0;  // no other device contributed
  view = fill(data);
  EXPECT_EQ("1h 00m", view.value("This Device"));
  EXPECT_EQ("--", view.value("Other Devices"));

  source.otherDevices = 2;
  source.scope = StatsSource::Scope::THIS_DEVICE;
  EXPECT_EQ("--", fill(data).value("Other Devices"));

  data.source = nullptr;
  EXPECT_EQ("--", fill(data).value("Other Devices"));
  EXPECT_EQ("1h 00m", fill(data).value("This Device"));
}

// The records StatsSource reads through Server::readDevice (a captureless function).
std::vector<statsParsers::DeviceStats> g_records;

bool readRecord(const size_t index, statsParsers::DeviceStats& out) {
  if (index >= g_records.size()) return false;
  out = g_records[index];
  return true;
}

statsParsers::DeviceStats recordOf(const char* id, const uint32_t seconds) {
  statsParsers::DeviceStats d{};
  snprintf(d.device.id, sizeof(d.device.id), "%s", id);
  d.sessions = 1;
  d.seconds = seconds;
  d.lastDay = kToday;
  return d;
}

// Three other devices merge into the one Other Devices row. A record with this
// device's id and one with the shared id are not counted.
TEST_F(AllDevicesTest, OtherDevicesRowSumsTheMergedDevices) {
  constexpr char kOwnId[] = "AABBCCDDEEFF";
  statsParsers::Summary server = {};
  for (const char* id : {"DEV1", "DEV2", "DEV3", "AABBCCDDEEFF", "crosspoint-reader"}) {
    snprintf(server.devices[server.deviceCount].id, sizeof(server.devices[0].id), "%s", id);
    server.deviceCount++;
  }
  server.devicesTotal = server.deviceCount;
  g_records = {recordOf("DEV1", 3600), recordOf("DEV2", 2 * 3600), recordOf("DEV3", 5 * 60),
               recordOf(kOwnId, 99 * 3600), recordOf("crosspoint-reader", 77 * 3600)};

  auto local = std::make_unique<StatsCache::Summary>();
  local->days[0] = static_cast<uint16_t>(kToday);
  local->daySeconds[0] = 600;
  local->dayCount = 1;
  local->readingDays = 1;
  local->sessions = 1;
  local->seconds = 600;

  statsParsers::DeviceStats scratch{};
  StatsSource::Server srv;
  srv.summary = &server;
  srv.deviceCount = g_records.size();
  srv.readDevice = readRecord;
  srv.scratch = &scratch;
  srv.ownId = kOwnId;
  auto built = std::make_unique<StatsSource::View>();
  StatsSource::build(*local, kToday, srv, *built);
  ASSERT_EQ(StatsSource::Scope::ALL_DEVICES, built->scope);
  ASSERT_EQ(3u, built->otherDevices);

  AllDevicesData data = okData();
  data.source = built.get();
  data.hasThisDevice = true;
  data.thisDeviceSeconds = 600;
  const RecordingView view = fill(data);
  EXPECT_EQ("10m", view.value("This Device"));
  EXPECT_EQ("3h 05m", view.value("Other Devices"));
}

}  // namespace
