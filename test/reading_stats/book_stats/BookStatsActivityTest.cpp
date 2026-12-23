#include <HalStorage.h>
#include <I18n.h>
#include <SecureHttpClient.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "BookStatsActivity.h"
#include "RecentBooksStore.h"
#include "readingstats/LocalStats.h"
#include "readingstats/SessionLogReader.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMerge.h"
#include "readingstats/sync/StatsPull.h"
#include "sync/SyncEngine.h"
#include "sync/SyncRequest.h"

// The real Book Stats screen over a session log, opened by another activity.

namespace {
timeState::State g_state = timeState::State::Trusted;
}

localStats::Today localStats::today() { return {9600, g_state}; }

namespace {

constexpr char kDoc[] = "0123456789abcdef0123456789abcdef";
constexpr char kOtherDoc[] = "ffffffffffffffffffffffffffffffff";
constexpr int32_t kDay = 9500;

std::string line(const int32_t day, const uint32_t seconds, const int toBp) {
  char out[220];
  const long long start = SessionLogReader::MIN_DATED_START + static_cast<long long>(day) * 86400 + 43200;
  snprintf(out, sizeof(out), "{\"doc\":\"%s\",\"start\":%lld,\"secs\":%u,\"tz\":0,\"to\":%d,\"title\":\"Dune\"}\n",
           kDoc, start, static_cast<unsigned>(seconds), toBp);
  return out;
}

class Caller final : public Activity {
 public:
  using Activity::Activity;
};

class BookStatsScreenTest : public ::testing::Test {
 protected:
  GfxRenderer renderer;
  MappedInputManager input;

  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    fake::reset();
    I18N.setLanguage(Language::EN);
    g_state = timeState::State::Trusted;
    RECENT_BOOKS.books.clear();
    syncEngine::documentIds.clear();
    Activity::stack.clear();
    Activity::pendingPops = 0;
    Activity::pops = 0;
    Activity::open(std::make_unique<Caller>("Caller", renderer, input));
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  void readOver(const int32_t lastDay) {
    fake::add(SessionLogReader::LOG_PATH, line(kDay, 600, 4000) + line(lastDay, 1200, 9900));
    ASSERT_NE(StatsCache::UpdateResult::FAILED, StatsCache::update());
  }

  void open(const uint32_t index = 0) {
    Activity::open(BookStatsActivity::create(renderer, input, index));
    EXPECT_EQ(0, RenderLock::held);
  }

  // Every text of every page.
  std::vector<std::string> allTexts() {
    renderer.texts.clear();
    Activity::stack.back()->render(RenderLock{});
    for (int page = 0; page < 6; page++) {
      input.pressed = MappedInputManager::Button::NavNext;
      const int before = Activity::stack.back()->updates;
      Activity::step();
      input.pressed.reset();
      if (Activity::stack.back()->updates == before) break;
      Activity::stack.back()->render(RenderLock{});
    }
    return renderer.texts;
  }
};

bool has(const std::vector<std::string>& texts, const char* text) {
  return std::find(texts.begin(), texts.end(), text) != texts.end();
}

TEST_F(BookStatsScreenTest, BackReturnsToTheCaller) {
  readOver(kDay + 2);
  Activity* caller = Activity::stack.back().get();
  open();
  for (const auto button :
       {MappedInputManager::Button::Confirm, MappedInputManager::Button::Left, MappedInputManager::Button::Right,
        MappedInputManager::Button::Up, MappedInputManager::Button::Down, MappedInputManager::Button::Power}) {
    input.released = button;
    input.pressed = button;
    Activity::step();
  }
  ASSERT_EQ(2u, Activity::stack.size());
  input.pressed.reset();
  input.released = MappedInputManager::Button::Back;
  Activity::step();
  ASSERT_EQ(1u, Activity::stack.size());
  EXPECT_EQ(caller, Activity::stack.back().get());
  EXPECT_EQ(1, Activity::pops);
}

TEST_F(BookStatsScreenTest, ShowsTheSixRowsAndADailyChartWithNoScopeLine) {
  readOver(kDay + 2);
  open();
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    Activity::stack.pop_back();
    open();
    const auto texts = allTexts();
    for (const char* label : {tr(STR_RS_STARTED), tr(STR_RS_FINISHED), tr(STR_RS_DAYS_TO_FINISH),
                              tr(STR_RS_READING_TIME), tr(STR_RS_SESSIONS), tr(STR_RS_AVG_SESSION)}) {
      EXPECT_TRUE(has(texts, label)) << label;
    }
    EXPECT_TRUE(has(texts, "Dune"));
    EXPECT_TRUE(has(texts, "100%"));
    EXPECT_TRUE(has(texts, tr(STR_RS_MINUTES_PER_DAY)));
    EXPECT_FALSE(has(texts, tr(STR_RS_MINUTES_PER_WEEK)));
    for (const char* scope : {"This Device", "All Devices", "Este dispositivo", "Todos los dispositivos"}) {
      for (const std::string& text : texts) EXPECT_EQ(std::string::npos, text.find(scope)) << text;
    }
    EXPECT_FALSE(has(texts, tr(STR_RS_ESTIMATED_NOTE)));
  }
}

TEST_F(BookStatsScreenTest, LongBookHasAWeeklyChart) {
  readOver(kDay + 20);
  open();
  const auto texts = allTexts();
  EXPECT_TRUE(has(texts, "Minutes per Week"));
  EXPECT_FALSE(has(texts, "Minutes per Day"));
}

TEST_F(BookStatsScreenTest, AuthorNeedsTheSameDocument) {
  readOver(kDay + 2);
  RECENT_BOOKS.books = {{"/other.epub", "Dune Messiah", "Someone Else", ""}};
  syncEngine::documentIds["/other.epub"] = kOtherDoc;
  open();
  EXPECT_FALSE(has(allTexts(), "Someone Else"));

  Activity::stack.pop_back();
  RECENT_BOOKS.books.push_back({"/dune.epub", "Dune", "Frank Herbert", ""});
  syncEngine::documentIds["/dune.epub"] = kDoc;
  open();
  const auto texts = allTexts();
  EXPECT_TRUE(has(texts, "Frank Herbert"));
  EXPECT_FALSE(has(texts, "Someone Else"));
}

TEST_F(BookStatsScreenTest, ServerMetadataFillsWhatThisReaderLacks) {
  readOver(kDay + 2);
  // Another device read the local book and one never opened here; both are finished on the server.
  const auto item = [](const char* doc, const char* title, const char* author) {
    return std::string("{\"device_id\":\"DEV00001\",\"document\":\"") + doc + "\",\"title\":\"" + title +
           "\",\"author\":\"" + author + "\",\"stats\":{\"sessions\":1,\"seconds\":600,\"pages\":9}}";
  };
  const auto finished = [](const char* doc) {
    return std::string("{\"document\":\"") + doc + "\",\"percentage\":1,\"finished_at\":1767700000}";
  };
  fakehttp::reset();
  fakehttp::reply(200, "{\"sessions\":1,\"seconds\":600,\"devices\":[{\"device_id\":\"DEV00001\"}]}");
  fakehttp::reply(404, "");  // overview
  fakehttp::reply(200, "{\"books\":[" + finished(kDoc) + "," + finished(kOtherDoc) + "]}");
  fakehttp::reply(404, "");  // the device's snapshot
  fakehttp::reply(200, "{\"items\":[" + item(kDoc, "Server Dune", "Server Herbert") + "," +
                           item(kOtherDoc, "Botchan", "Natsume Soseki") + "],\"next\":null}");
  fakehttp::reply(404, "");  // the local book's activity
  {
    SyncRequest sync;
    ASSERT_EQ(StatsPull::State::OK,
              StatsPull::download(sync, StatsSyncClient::Mode::REFRESH, StatsPull::State::OK, nullptr));
  }
  ASSERT_TRUE(fakehttp::responses.empty());

  open(StatsMerge::SERVER_ROW | 1);
  auto texts = allTexts();
  EXPECT_TRUE(has(texts, "Botchan"));
  EXPECT_TRUE(has(texts, "Natsume Soseki"));
  EXPECT_FALSE(has(texts, kOtherDoc));

  // The local title stays; the author is the server's until Recent Books knows it.
  Activity::stack.pop_back();
  open();
  texts = allTexts();
  EXPECT_TRUE(has(texts, "Dune"));
  EXPECT_TRUE(has(texts, "Server Herbert"));
  Activity::stack.pop_back();
  RECENT_BOOKS.books.push_back({"/dune.epub", "Dune", "Frank Herbert", ""});
  syncEngine::documentIds["/dune.epub"] = kDoc;
  open();
  texts = allTexts();
  EXPECT_TRUE(has(texts, "Frank Herbert"));
  EXPECT_FALSE(has(texts, "Server Herbert"));
}

// More books than the cache keeps: the figures are this reader's, with a note when there is another reader.
TEST_F(BookStatsScreenTest, ACutBookListShowsTheNoteOnlyWithAnotherReader) {
  readOver(kDay + 2);
  std::string books;
  for (size_t i = 0; i <= statsParsers::MAX_ACTIVITY_BOOKS; i++) {
    char doc[33];
    snprintf(doc, sizeof(doc), "%032x", static_cast<unsigned>(i + 1));
    books += std::string(i ? "," : "") + "{\"document\":\"" + doc + "\",\"percentage\":0.5}";
  }
  for (const bool other : {true, false}) {
    fakehttp::reset();
    fakehttp::reply(200, std::string("{\"sessions\":1,\"seconds\":600,\"devices\":[") +
                             (other ? "{\"device_id\":\"DEV00001\"}" : "") + "]}");
    fakehttp::reply(404, "");  // overview
    fakehttp::reply(200, "{\"books\":[" + books + "]}");
    for (int i = 0; i < 8; i++) fakehttp::reply(404, "");
    {
      SyncRequest sync;
      StatsPull::download(sync, StatsSyncClient::Mode::REFRESH, StatsPull::State::OK, nullptr);
    }
    for (const bool byDocument : {false, true}) {
      Activity::open(byDocument ? BookStatsActivity::createForDocument(renderer, input, kDoc)
                                : BookStatsActivity::create(renderer, input, 0));
      const auto texts = allTexts();
      EXPECT_TRUE(has(texts, "Dune"));
      EXPECT_EQ(other, has(texts, tr(STR_RS_CUT_READERS))) << byDocument;
      Activity::stack.pop_back();
    }
  }
}

TEST_F(BookStatsScreenTest, EstimatedNoteFollowsTheTimeState) {
  readOver(kDay + 2);
  for (const auto state : {timeState::State::Estimated, timeState::State::Drifting}) {
    g_state = state;
    open();
    EXPECT_TRUE(has(allTexts(), tr(STR_RS_ESTIMATED_NOTE))) << static_cast<int>(state);
    Activity::stack.pop_back();
  }
}

TEST_F(BookStatsScreenTest, NeverSyncedShowsDashesAndNoChart) {
  readOver(kDay + 2);
  g_state = timeState::State::NeverSynced;
  open();
  const auto texts = allTexts();
  EXPECT_EQ(3, std::count(texts.begin(), texts.end(), "--"));
  EXPECT_FALSE(has(texts, "Minutes per Day"));
  EXPECT_FALSE(has(texts, "Minutes per Week"));
  EXPECT_FALSE(has(texts, tr(STR_RS_ESTIMATED_NOTE)));
}

TEST_F(BookStatsScreenTest, UnreadableBookShowsTheError) {
  readOver(kDay + 2);
  open(7);
  const auto texts = allTexts();
  EXPECT_TRUE(has(texts, tr(STR_FILE_OPEN_FAILED)));
  EXPECT_FALSE(has(texts, tr(STR_RS_SESSIONS)));
}

TEST_F(BookStatsScreenTest, OpensByDocumentInEitherCaseAlsoInProgress) {
  fake::add(SessionLogReader::LOG_PATH, line(kDay, 600, 4000));
  ASSERT_NE(StatsCache::UpdateResult::FAILED, StatsCache::update());
  for (const char* document : {"0123456789abcdef0123456789abcdef", "0123456789ABCDEF0123456789ABCDEF"}) {
    Activity::open(BookStatsActivity::createForDocument(renderer, input, document));
    const auto texts = allTexts();
    EXPECT_TRUE(has(texts, "Dune"));
    EXPECT_TRUE(has(texts, "40%"));
    EXPECT_TRUE(has(texts, "10m"));
    Activity::stack.pop_back();
  }
  Activity::open(BookStatsActivity::createForDocument(renderer, input, kOtherDoc));
  EXPECT_TRUE(has(allTexts(), tr(STR_FILE_OPEN_FAILED)));
}

// The Timeline lists every book the other readers sent, also one the activity does not hold.
TEST_F(BookStatsScreenTest, ABookOfOtherReadersOpensByDocumentWithoutAPercent) {
  readOver(kDay + 2);
  const std::string item = std::string("{\"device_id\":\"DEV00001\",\"document\":\"") + kOtherDoc +
                           "\",\"title\":\"Botchan\",\"author\":\"Natsume Soseki\","
                           "\"stats\":{\"sessions\":1,\"seconds\":600,\"pages\":9}}";
  std::string many = "{\"device_id\":\"DEV00001\"}";  // more readers than the cache keeps
  for (size_t i = 0; i < statsParsers::MAX_DEVICES; i++)
    many += ",{\"device_id\":\"MORE" + std::to_string(1000 + i) + "\"}";
  struct Case {
    bool listed, cut;
  };
  for (const auto [listed, cut] : {Case{false, false}, Case{true, false}, Case{false, true}}) {
    const std::string activity =
        listed ? std::string("{\"document\":\"") + kOtherDoc + "\",\"percentage\":0.5}" : std::string();
    fakehttp::reset();
    fakehttp::reply(200, std::string("{\"sessions\":1,\"seconds\":600,\"devices\":[") +
                             (cut ? many : "{\"device_id\":\"DEV00001\"}") + "]}");
    fakehttp::reply(404, "");  // overview
    fakehttp::reply(200, "{\"books\":[" + activity + "]}");
    fakehttp::reply(404, "");  // the device's snapshot
    fakehttp::reply(200, "{\"items\":[" + item + "],\"next\":null}");
    {
      SyncRequest sync;
      ASSERT_EQ(StatsPull::State::OK,
                StatsPull::download(sync, StatsSyncClient::Mode::REFRESH, StatsPull::State::OK, nullptr));
    }
    Activity::open(BookStatsActivity::createForDocument(renderer, input, kOtherDoc));
    const auto texts = allTexts();
    EXPECT_TRUE(has(texts, "Botchan")) << listed;
    EXPECT_TRUE(has(texts, "10m")) << listed;
    EXPECT_EQ(cut, has(texts, tr(STR_RS_CUT_READERS)));
    for (const std::string& text : texts) EXPECT_EQ(std::string::npos, text.find('%')) << text;
    Activity::stack.pop_back();
  }
}

}  // namespace
