#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#include "AllDevicesActivity.h"
#include "EpdFont.h"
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

// 3 books at 100% (one finished in 2026, one in 2025, one in 2024) and one at 40%.
statsParsers::Activity sampleActivity() {
  statsParsers::Activity a = {};
  a.bookCount = 4;
  a.booksTotal = 4;
  a.books[0].percentageBp = StatsMath::FINISHED_BP;
  a.books[0].finishedAt = noonOf(kToday);
  a.books[1].percentageBp = StatsMath::FINISHED_BP;
  a.books[1].finishedAt = noonOf(9400);  // 2025
  a.books[2].percentageBp = StatsMath::FINISHED_BP;
  a.books[2].finishedAt = noonOf(9000);
  a.books[3].percentageBp = 4000;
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
    data.thisDeviceId = "BBBB2222";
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
                                             "X4 Pro (this device)",
                                             "December 17, 2026",
                                             "Kindle Fire",
                                             "December 10, 2026"};
  EXPECT_EQ(expected, view.labels());
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ("heading", view.items[5].kind);
  EXPECT_EQ("heading", view.items[12].kind);
  EXPECT_EQ("note", view.items[14].kind);
  EXPECT_EQ("note", view.items[16].kind);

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
  EXPECT_EQ("", view.value("X4 Pro (this device)"));
  EXPECT_EQ("", view.value("Kindle Fire"));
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
  EXPECT_EQ("Today", view.items[2].label);
  EXPECT_EQ("58m", view.value("Today"));
}

TEST_F(AllDevicesTest, OnlyOverviewCachedHidesSummaryFigures) {
  AllDevicesData data = okData();
  data.summary = nullptr;
  const RecordingView view = fill(data);

  const std::vector<std::string> expected = {"Today",        "This Week",      "Current Streak",    "Longest Streak",
                                             "Totals",       "Total Time",     "Sessions",          "Reading Days",
                                             "Pages Turned", "Books Finished", "Finished This Year"};
  EXPECT_EQ(expected, view.labels());
  EXPECT_EQ(0u, view.count("note"));
  EXPECT_EQ(1u, view.count("heading"));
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
  ASSERT_GE(view.items.size(), 4u);
  EXPECT_EQ("note", view.items[0].kind);
  EXPECT_EQ("Current Streak", view.items[1].label);
  EXPECT_EQ("Totals", view.items[3].label);

  // A summary from another day: the current streak may have ended.
  summary.anchorDay = kToday - 1;
  const RecordingView stale = fill(data);
  EXPECT_EQ("--", stale.value("Current Streak"));
  EXPECT_EQ("30 days", stale.value("Longest Streak"));
}

TEST_F(AllDevicesTest, DuplicateIdOfThisDeviceIsListedOnce) {
  summary = {};
  summary.devicesTotal = 8;
  summary.deviceCount = 8;
  for (int i = 0; i < 8; i++) {
    char name[16];
    snprintf(name, sizeof(name), "Reader %d", i);
    setDevice(summary.devices[i], i < 2 ? "SELF" : "other", name, noonOf(kToday));
  }
  AllDevicesData data = okData();
  data.thisDeviceId = "self";
  const RecordingView view = fill(data);

  EXPECT_EQ("", view.value("Reader 0 (this device)"));
  EXPECT_EQ("", view.value("Reader 1"));
  EXPECT_EQ("<missing>", view.value("Reader 1 (this device)"));
  EXPECT_LE(view.items.size(), static_cast<size_t>(PagedStatsView::kMaxItems));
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

TEST_F(AllDevicesTest, DeviceListIsCappedAndKeepsThisDeviceFirst) {
  summary = {};
  summary.devicesTotal = 8;
  summary.deviceCount = 8;
  for (int i = 0; i < 8; i++) {
    char id[8], name[16];
    snprintf(id, sizeof(id), "dev%d", i);
    snprintf(name, sizeof(name), "Reader %d", i);
    setDevice(summary.devices[i], id, name, noonOf(kToday - i));
  }
  AllDevicesData data = okData();
  data.state = State::FAILED;  // worst case: one more note
  data.thisDeviceId = "DEV7";  // last in the server list
  const RecordingView view = fill(data);

  size_t devicesAt = 0;
  while (devicesAt < view.items.size() && view.items[devicesAt].label != "Devices") devicesAt++;
  ASSERT_LT(devicesAt + 1, view.items.size());
  EXPECT_EQ("Reader 7 (this device)", view.items[devicesAt + 1].label);
  size_t deviceRows = 0;
  for (size_t i = devicesAt + 1; i < view.items.size(); i++) deviceRows += view.items[i].kind == "row" ? 1 : 0;
  EXPECT_EQ(static_cast<size_t>(kAllDevicesMaxDevices), deviceRows);
  EXPECT_EQ("Reader 0", view.items[devicesAt + 3].label);
  EXPECT_LE(view.items.size(), static_cast<size_t>(PagedStatsView::kMaxItems));
}

TEST_F(AllDevicesTest, DeviceWithoutNameUsesItsIdAndNoDateShowsDash) {
  summary = {};
  summary.devicesTotal = 2;
  summary.deviceCount = 2;
  setDevice(summary.devices[0], "abc123", "", noonOf(kToday));
  setDevice(summary.devices[1], "def456", "Old Reader", 0);
  AllDevicesData data = okData();
  data.thisDeviceId = "not-listed";
  const RecordingView view = fill(data);

  EXPECT_EQ("", view.value("abc123"));
  EXPECT_EQ("--", view.value("Old Reader"));
  const std::vector<std::string> labels = view.labels();
  ASSERT_GE(labels.size(), 4u);
  const std::vector<std::string> tail(labels.end() - 3, labels.end());
  EXPECT_EQ((std::vector<std::string>{"abc123", "December 17, 2026", "Old Reader"}), tail);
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

  EXPECT_STREQ(tr(STR_RS_ACTION_REFRESH), actionLabel(A::REFRESH));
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
  data.thisDeviceId = "BBBB2222";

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
      EXPECT_NE("<missing>",
                view.value(language == Language::ES ? "X4 Pro (este dispositivo)" : "X4 Pro (this device)"));
    }
  }
}

}  // namespace
