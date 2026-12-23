#include <HalClock.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "ProgressTitles.h"
#include "SessionLogReader.h"
#include "StatsMerge.h"
#include "StatsPull.h"
#include "StatsRefresh.h"
#include "TimelineStore.h"
#include "UploadState.h"
#include "sync/SyncRequest.h"

namespace {

using Bodies = std::vector<fakehttp::Response>;

// The documents of get/progress_page.json, in its order, and of get/progress_last_page.json.
const std::string DOC_FOUND = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
const std::string DOC_NULL = "b2c3d4e5f60718293a4b5c6d7e8f90a1";
const std::string DOC_LAST = "c3d4e5f60718293a4b5c6d7e8f90a1b2";
const std::string DOC_LOCAL = "0123456789abcdef0123456789abcdef";
const std::string PAGE_1 = "https://sync.test/api/v1/progress?limit=16";
const std::string PAGE_2 = PAGE_1 + "&cursor=1783900000%3Ab2c3d4e5f60718293a4b5c6d7e8f90a1";
const std::string LOG = SessionLogReader::LOG_PATH;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t DAY = 9800;

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  EXPECT_FALSE(text.str().empty()) << name;
  return text.str();
}

bool startsWith(const std::string& text, const std::string& prefix) { return text.rfind(prefix, 0) == 0; }

std::string docId(const size_t n) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032zx", n);
  return doc;
}

void append(const std::string& doc, const std::string& title, const int to = 5000) {
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + doc +
                     "\",\"start\":" + std::to_string(EPOCH + int64_t{DAY} * 86400 + 3600) +
                     ",\"secs\":600,\"tz\":0,\"from\":0,\"to\":" + std::to_string(to) + ",\"title\":\"" + title +
                     "\",\"path\":\"/books/a.epub\"}\n");
}

// One page of the list, with an item for each document. title: null when empty.
std::string page(const std::vector<std::string>& docs, const std::string& title, const std::string& next) {
  std::string body = "{\"items\":[";
  for (size_t i = 0; i < docs.size(); i++) {
    if (i) body += ",";
    body += "{\"document\":\"" + docs[i] + "\",\"title\":" + (title.empty() ? "null" : "\"" + title + "\"") +
            ",\"author\":null}";
  }
  return body + "],\"next\":" + (next.empty() ? "null" : "\"" + next + "\"") + "}";
}

class ProgressTitlesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::chipNow = 0;
    fake::now = 1800000000;
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
    fake::nextRandom = 0;
    fake::failReplace = false;
    append(DOC_LOCAL, "Local");
  }

  // A refresh whose activity has these books, open ones after the first `finished`, and whose other reader has a row
  // (title) for each entry of rows.
  void pull(const std::vector<std::string>& books, const size_t finished,
            const std::map<std::string, std::string>& rows = {}) {
    std::string activity = "{\"pages_total\":1,\"books\":[";
    for (size_t i = 0; i < books.size(); i++) {
      if (i) activity += ",";
      activity += "{\"document\":\"" + books[i] +
                  "\",\"started_at\":1790000000,\"last_at\":1790600000,\"percentage\":" +
                  (i < finished ? "1,\"finished_at\":1790600000}" : "0.5,\"finished_at\":null}");
    }
    activity += "]}";
    std::string deviceBooks = "{\"items\":[";
    for (const auto& [doc, title] : rows) {
      if (deviceBooks.back() == '}') deviceBooks += ",";
      deviceBooks += "{\"device_id\":\"A1B2C3D4\",\"document\":\"" + doc +
                     "\",\"title\":" + (title.empty() ? "null" : "\"" + title + "\"") +
                     ",\"author\":null,\"stats\":{\"sessions\":1,\"seconds\":60}}";
    }
    deviceBooks += "],\"next\":null}";
    fakehttp::onRequest = [=](const fakehttp::Request& request) {
      const std::string url = request.url.substr(std::strlen("https://sync.test/api/v1/"));
      fakehttp::Response answer{404, ""};
      if (startsWith(url, "bookmarks/")) answer = {200, fixture("auth/probe_offered.json")};
      if (startsWith(url, "stats/sessions")) answer = {200, "{}"};
      if (startsWith(url, "stats/counters/")) answer = {200, fixture("auth/counters_ack.json")};
      if (startsWith(url, "stats/summary")) answer = {200, fixture("get/summary.json")};
      if (startsWith(url, "stats/overview")) answer = {200, fixture("get/overview.json")};
      if (startsWith(url, "stats/activity")) answer = {200, activity};
      if (startsWith(url, "stats/global")) answer = {200, fixture("get/device_stats.json")};
      if (startsWith(url, "stats/books?")) answer = {200, deviceBooks};
      fakehttp::responses.push_back(answer);
    };
    {
      SyncRequest sync;
      ASSERT_EQ(refreshStats(sync), StatsPull::State::OK);
    }
    fakehttp::reset();
  }

  // The URLs the lookup asked for, answered in order; after the last answer the connection is gone.
  static std::vector<std::string> lookUp(const Bodies& answers, const StatsPull::CutFn cut = nullptr) {
    fakehttp::reset();
    for (const auto& answer : answers) fakehttp::responses.push_back(answer);
    {
      SyncRequest sync;
      progressTitles::fetch(sync, StatsSyncClient::Mode::SLEEP, cut);
    }
    std::vector<std::string> urls;
    for (const auto& request : fakehttp::requests) urls.push_back(request.url);
    fakehttp::reset();
    return urls;
  }

  static std::map<std::string, std::string> cached() {
    std::map<std::string, std::string> titles;
    StatsPull::forEachBookTitle(
        [](const statsParsers::BookTitle& found, void* out) {
          (*static_cast<std::map<std::string, std::string>*>(out))[found.document] = found.title;
        },
        &titles);
    return titles;
  }
};

using Titles = std::map<std::string, std::string>;
using Urls = std::vector<std::string>;

TEST_F(ProgressTitlesTest, NothingIsSentWhenEveryFinishedBookHasATitle) {
  append(DOC_LOCAL, "Local", 10000);
  // The local title, a row's title, and an open book without one.
  pull({DOC_LOCAL, DOC_FOUND, DOC_NULL}, 2, {{DOC_FOUND, "From a row"}});
  EXPECT_EQ(lookUp({}), Urls{});
}

// StatsMerge::countFinished, on the same cache: the hub and the Statistics sleep page show this count.
TEST_F(ProgressTitlesTest, TheFinishedCountTakesEachBookOfTheAccountOnce) {
  append(docId(1), "Finished here", 9900);
  append(docId(2), "Open here", 5000);
  ASSERT_NE(StatsCache::update(), StatsCache::UpdateResult::FAILED);
  const auto local = StatsMerge::countFinished(0);
  EXPECT_TRUE(local.known);
  EXPECT_EQ(local.total, 1u);  // nothing cached: this reader's books
  EXPECT_FALSE(local.othersLeftOut);

  // Finished on both sides, only on another reader (open here), only there; the last one is open everywhere.
  pull({docId(1), docId(2), docId(3), docId(4)}, 3);
  const auto account = StatsMerge::countFinished(2026);
  EXPECT_TRUE(account.known);
  EXPECT_EQ(account.total, 3u);
  EXPECT_FALSE(account.othersLeftOut);
  EXPECT_EQ(account.thisYear, 3u);
  EXPECT_EQ(StatsMerge::countFinished(2025).thisYear, 0u);
  EXPECT_EQ(StatsMerge::countFinished(0).thisYear, 0u);

  // A list longer than the parser keeps is not merged, and the count says so.
  std::vector<std::string> books;
  for (size_t i = 0; i <= statsParsers::MAX_ACTIVITY_BOOKS; i++) books.push_back(docId(i + 1));
  pull(books, books.size());
  EXPECT_EQ(StatsMerge::countFinished(0).total, 1u);
  EXPECT_TRUE(StatsMerge::countFinished(0).othersLeftOut);

  fake::reset();
  EXPECT_FALSE(StatsMerge::countFinished(0).known);
}

TEST_F(ProgressTitlesTest, NothingIsSentWithoutACacheOrWhenTheScreensShowLocalDataOnly) {
  EXPECT_EQ(lookUp({}), Urls{});
  std::vector<std::string> books;
  for (size_t i = 0; i <= statsParsers::MAX_ACTIVITY_BOOKS; i++) books.push_back(docId(i + 1));
  pull(books, books.size());
  EXPECT_EQ(lookUp({}), Urls{});
}

TEST_F(ProgressTitlesTest, StopsOnThePageThatHasTheLastWantedBookAndTheScreensShowIt) {
  append(DOC_FOUND, "");
  pull({DOC_FOUND}, 1);
  const std::string log = fake::contents(LOG);
  const std::string counter = fake::contents(UploadState::PATH);
  EXPECT_EQ(lookUp({{200, fixture("get/progress_page.json")}}), Urls{PAGE_1});
  EXPECT_EQ(cached(), (Titles{{DOC_FOUND, "Foundryside"}}));
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH), counter);

  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::loadServerBooks(*server));
  ASSERT_EQ(server->count, 1u);
  EXPECT_STREQ(server->books[0].title, "Foundryside");
  EXPECT_STREQ(server->books[0].author, "Robert Jackson Bennett");
  StatsMerge::ServerBook book;
  bool found = false;
  std::unique_ptr<statsParsers::BookActivity> days;
  ASSERT_TRUE(StatsMerge::loadServerBook(DOC_FOUND.c_str(), book, found, days));
  EXPECT_STREQ(book.title, "Foundryside");
  const auto timeline = TimelineStore::load(DAY);
  ASSERT_TRUE(timeline);
  bool listed = false;
  for (size_t i = 0; i < timeline->size(); i++) {
    char doc[33];
    timeline->document(timeline->entry(i), doc);
    if (doc != DOC_FOUND) continue;
    listed = true;
    EXPECT_STREQ(timeline->title(timeline->entry(i)), "Foundryside");
  }
  EXPECT_TRUE(listed);

  // The title is known now, and the next refresh keeps it.
  EXPECT_EQ(lookUp({}), Urls{});
  pull({DOC_FOUND}, 1);
  EXPECT_EQ(lookUp({}), Urls{});
  EXPECT_EQ(cached(), (Titles{{DOC_FOUND, "Foundryside"}}));
}

TEST_F(ProgressTitlesTest, PassesTheCursorBackAndStopsAtTheLastPage) {
  pull({DOC_LAST, docId(7)}, 2);  // the list has no docId(7)
  EXPECT_EQ(lookUp({{200, fixture("get/progress_page.json")}, {200, fixture("get/progress_last_page.json")}}),
            (Urls{PAGE_1, PAGE_2}));
  EXPECT_EQ(cached(), (Titles{{DOC_LAST, "Piranesi"}}));
}

TEST_F(ProgressTitlesTest, StopsAfterTheMostPages) {
  pull({DOC_FOUND}, 1);
  const fakehttp::Response other{200, page({docId(1)}, "Other", "more")};
  EXPECT_EQ(lookUp(Bodies(PROGRESS_TITLES_MAX_PAGES + 2, other)).size(), size_t{PROGRESS_TITLES_MAX_PAGES});
  EXPECT_EQ(cached(), Titles{});
}

TEST_F(ProgressTitlesTest, ANullTitleStaysUntitledAndEndsTheSearchForThatBook) {
  pull({DOC_NULL}, 1);
  const std::string before = fake::contents(StatsPull::PATH);
  EXPECT_EQ(lookUp({{200, fixture("get/progress_page.json")}}), Urls{PAGE_1});
  EXPECT_EQ(fake::contents(StatsPull::PATH), before);
  auto server = std::make_unique<StatsMerge::ServerBooks>();
  ASSERT_TRUE(StatsMerge::loadServerBooks(*server));
  StatsMerge::MergedBook merged;
  StatsMerge::serverOnlyBook(server->books[0], merged);
  EXPECT_STREQ(merged.book.title, "");
}

TEST_F(ProgressTitlesTest, AnAnswerItCannotUseEndsTheLookupAndKeepsWhatWasFound) {
  const std::string first = fixture("get/progress_page.json");
  std::string tooLong = fixture("get/progress_last_page.json");
  tooLong.resize(PROGRESS_TITLES_MAX_BODY + 1, ' ');
  for (const fakehttp::Response& second :
       {fakehttp::Response{403, "{\"message\":\"bad cursor\"}"}, fakehttp::Response{404, ""},
        fakehttp::Response{401, ""}, fakehttp::Response{500, ""}, fakehttp::Response{200, tooLong},
        fakehttp::Response{200, "{\"next\":null}"}, fakehttp::Response{200, "not json"}}) {
    SetUp();
    pull({DOC_FOUND, DOC_LAST}, 2);
    EXPECT_EQ(lookUp({{200, first}, second, {200, first}}), (Urls{PAGE_1, PAGE_2})) << second.status;
    EXPECT_EQ(cached(), (Titles{{DOC_FOUND, "Foundryside"}})) << second.status;
    EXPECT_EQ(StatsPull::state(), StatsPull::State::OK);
  }
}

TEST_F(ProgressTitlesTest, ACutSendsNoFurtherPage) {
  pull({DOC_LAST}, 1);
  EXPECT_EQ(lookUp({{200, fixture("get/progress_page.json")}}, [] { return true; }), Urls{});
  EXPECT_EQ(lookUp({{200, fixture("get/progress_page.json")}}, [] { return !fakehttp::requests.empty(); }),
            Urls{PAGE_1});
}

// The parser refuses to take more than PROGRESS_TITLES_MAX_HEAP, so a page that parses stayed under it.
TEST_F(ProgressTitlesTest, TheFieldsNobodyWantsTakeNoHeap) {
  const std::string body = fixture("get/progress_page.json");
  const std::string filler(PROGRESS_TITLES_MAX_HEAP + 4096, 'x');
  for (const char* const field : {"\"Fantasy\"", "\"Violence\"", "\"tense\"", "\"https://covers", "\"foundryside\""}) {
    SetUp();
    pull({DOC_FOUND}, 1);
    std::string big = body;
    big.insert(big.find(field) + 1, filler);
    ASSERT_LT(big.size(), PROGRESS_TITLES_MAX_BODY);
    lookUp({{200, big}});
    EXPECT_EQ(cached(), (Titles{{DOC_FOUND, "Foundryside"}})) << field;
  }
  // The same text in a field that is kept passes the cap.
  SetUp();
  pull({DOC_FOUND}, 1);
  std::string big = body;
  big.insert(big.find("Foundryside"), filler);
  lookUp({{200, big}});
  EXPECT_EQ(cached(), Titles{});
}

TEST_F(ProgressTitlesTest, AFullPageOfOrdinaryTitlesFitsAndLongTextsAreCut) {
  std::vector<std::string> docs;
  for (size_t i = 0; i < PROGRESS_TITLES_LIMIT; i++) docs.push_back(docId(i + 1));
  pull({docs.back()}, 1);
  lookUp({{200, page(docs, std::string(120, 'a'), "")}});
  EXPECT_EQ(cached(), (Titles{{docs.back(), std::string(60, 'a') + "\xE2\x80\xA6"}}));
}

TEST_F(ProgressTitlesTest, PastTheCapTheOldestTitleGoesFirst) {
  const auto titles = [](const size_t from, const size_t count) {
    std::vector<statsParsers::BookTitle> all(count);
    for (size_t i = 0; i < count; i++) {
      std::snprintf(all[i].document, sizeof(all[i].document), "%s", docId(from + i).c_str());
      std::snprintf(all[i].title, sizeof(all[i].title), "T%zu", from + i);
    }
    return all;
  };
  pull({DOC_FOUND}, 1);
  const auto first = titles(1, 30);
  const auto second = titles(31, 5);
  ASSERT_TRUE(StatsPull::saveBookTitles(first.data(), first.size()));
  ASSERT_TRUE(StatsPull::saveBookTitles(second.data(), second.size()));
  const Titles kept = cached();
  EXPECT_EQ(kept.size(), StatsPull::MAX_BOOK_TITLES);
  EXPECT_EQ(kept.count(docId(3)), 0u);
  EXPECT_EQ(kept.count(docId(4)), 1u);
  EXPECT_EQ(kept.count(docId(35)), 1u);
}

TEST_F(ProgressTitlesTest, SavingTitlesKeepsEveryOtherRecordAndNeedsAValidCache) {
  statsParsers::BookTitle title{};
  std::snprintf(title.document, sizeof(title.document), "%s", DOC_FOUND.c_str());
  EXPECT_FALSE(StatsPull::saveBookTitles(&title, 1));  // no title in it
  std::snprintf(title.title, sizeof(title.title), "Found");
  EXPECT_FALSE(StatsPull::saveBookTitles(&title, 1));
  EXPECT_FALSE(Storage.exists(StatsPull::PATH));

  pull({DOC_FOUND}, 1);
  const std::string before = fake::contents(StatsPull::PATH);
  fake::now += 3600;
  ASSERT_TRUE(StatsPull::saveBookTitles(&title, 1));
  std::string after = fake::contents(StatsPull::PATH);
  constexpr size_t STATE = StatsPull::RECORD_HEADER_SIZE + StatsPull::STATE_SIZE;
  constexpr size_t ADDED = StatsPull::RECORD_HEADER_SIZE + sizeof(statsParsers::BookTitle);
  ASSERT_EQ(after.size(), before.size() + ADDED);
  after.erase(before.size() - STATE, ADDED);
  EXPECT_EQ(after, before);

  fake::failReplace = true;
  EXPECT_FALSE(StatsPull::saveBookTitles(&title, 1));
}

// The damage comes after the first title, so the scan has already counted one when it stops.
TEST_F(ProgressTitlesTest, ARefreshReplacesACacheDamagedAfterItsTitles) {
  constexpr size_t STATE = StatsPull::RECORD_HEADER_SIZE + StatsPull::STATE_SIZE;
  statsParsers::BookTitle titles[2] = {};
  for (size_t i = 0; i < 2; i++) {
    std::snprintf(titles[i].document, sizeof(titles[i].document), "%s", docId(i + 1).c_str());
    std::snprintf(titles[i].title, sizeof(titles[i].title), "Found");
  }
  pull({DOC_FOUND}, 1);
  ASSERT_TRUE(StatsPull::saveBookTitles(titles, 2));
  const std::string whole = fake::contents(StatsPull::PATH);
  std::string badTitle = whole;
  badTitle[whole.size() - STATE - 1] ^= 1;
  std::string badState = whole;
  badState.back() ^= 1;
  for (const std::string& damaged : {badTitle, badState, whole.substr(0, whole.size() - 1), whole + "x"}) {
    fake::add(StatsPull::PATH, damaged);
    pull({DOC_FOUND}, 1);  // expects OK
    EXPECT_NE(fake::contents(StatsPull::PATH), damaged);
    EXPECT_EQ(StatsPull::state(), StatsPull::State::OK);
    EXPECT_EQ(cached(), Titles{});
  }
}

}  // namespace
