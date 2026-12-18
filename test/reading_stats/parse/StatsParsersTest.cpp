#include <ArduinoJson.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <SecureHttpClient.h>
#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "StatsParsers.h"
#include "StatsSyncClient.h"
#include "sync/SyncRequest.h"

namespace {
using Outcome = StatsSyncClient::Outcome;
constexpr char BASE[] = "https://sync.test";
constexpr char BOOK[] = "a1b2c3d4e5f60718293a4b5c6d7e8f90";

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/get/" + name);
  std::stringstream text;
  text << in.rdbuf();
  EXPECT_FALSE(text.str().empty()) << name;
  return text.str();
}

// Inserts text right after the opening brace of a JSON object.
std::string withField(const std::string& body, const std::string& field) {
  return "{" + field + "," + body.substr(body.find('{') + 1);
}

// Pads body with trailing spaces to exactly size bytes; still valid JSON.
std::string padded(std::string body, const size_t size) {
  body.resize(size, ' ');
  return body;
}

std::string activityBook(const std::string& document) {
  return "{\"document\":\"" + document + "\",\"percentage\":1,\"finished_at\":1790600000}";
}

class StatsParsers : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
    sync = std::make_unique<SyncRequest>();
    client = std::make_unique<StatsSyncClient>(*sync, true, StatsSyncClient::Mode::REFRESH);
  }
  std::unique_ptr<SyncRequest> sync;
  std::unique_ptr<StatsSyncClient> client;
};

TEST_F(StatsParsers, SummaryReadsTheDocumentedFields) {
  fakehttp::reply(200, fixture("summary.json"));
  statsParsers::Summary summary;
  ASSERT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(fakehttp::requests[0].method, "GET");
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/summary");
  EXPECT_EQ(summary.sessions, 402u);
  EXPECT_EQ(summary.seconds, 190300u);
  EXPECT_EQ(summary.pages, 9500u);
  EXPECT_EQ(summary.serverCompleted, 15u);
  EXPECT_EQ(summary.tod[0], 36000u);
  EXPECT_EQ(summary.tod[3], 31000u);
  EXPECT_EQ(summary.dow[0], 20000u);
  EXPECT_EQ(summary.dow[6], 34300u);
  EXPECT_EQ(summary.anchorDay, 9650);
  ASSERT_TRUE(summary.hasHistory);
  EXPECT_EQ(summary.history[0], 0x3F);  // the newest six days
  EXPECT_EQ(summary.history[1], 0xFC);  // days 10..15 of the 21-day run
  EXPECT_EQ(summary.history[91], 0);
  EXPECT_EQ(summary.streak, 21u);
  EXPECT_EQ(summary.currentStreak, 6u);
  ASSERT_EQ(summary.deviceCount, 1);
  EXPECT_EQ(summary.devicesTotal, 1);
  EXPECT_STREQ(summary.devices[0].id, "A1B2C3D4");
  EXPECT_STREQ(summary.devices[0].name, "CrossInk");
  EXPECT_EQ(summary.devices[0].updatedAt, 1752345678u);
}

TEST_F(StatsParsers, SummaryOfASessionsOnlyAccountDefaultsTheRest) {
  fakehttp::reply(200, "{\"sessions\":3,\"seconds\":600,\"history_b64\":\"not base64!\",\"anchor_day\":9650}");
  statsParsers::Summary summary;
  ASSERT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::OK);
  EXPECT_EQ(summary.seconds, 600u);
  EXPECT_EQ(summary.pages, 0u);
  EXPECT_EQ(summary.serverCompleted, 0u);
  EXPECT_FALSE(summary.hasHistory);
  EXPECT_EQ(summary.deviceCount, 0);
}

TEST_F(StatsParsers, SummaryCapsTheDeviceListAndCutsLongNames) {
  std::string devices = "[";
  for (int i = 0; i < 10; ++i) {
    if (i) devices += ",";
    devices += "{\"device_id\":\"D" + std::to_string(i) + "\",\"device\":\"Reader\"}";
  }
  devices += "]";
  // 30 ASCII bytes then a 3-byte character: a cut at 31 bytes would split it.
  const std::string longName = std::string(30, 'n') + "\xE2\x82\xAC" + "tail";
  devices.replace(devices.find("Reader"), 6, longName);
  devices.replace(devices.find("\"D0\""), 4, "\"" + std::string(40, 'X') + "\"");
  fakehttp::reply(200, "{\"sessions\":1,\"seconds\":10,\"devices\":" + devices + "}");
  statsParsers::Summary summary;
  ASSERT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::OK);
  EXPECT_EQ(summary.deviceCount, statsParsers::MAX_DEVICES);
  EXPECT_EQ(summary.devicesTotal, 10);
  EXPECT_EQ(std::string(summary.devices[0].name), std::string(30, 'n'));
  EXPECT_EQ(std::string(summary.devices[0].id), std::string(32, 'X'));
  EXPECT_STREQ(summary.devices[7].id, "D7");
}

TEST_F(StatsParsers, OverviewReadsTheDocumentedFields) {
  fakehttp::reply(200, fixture("overview.json"));
  statsParsers::Overview overview;
  ASSERT_EQ(statsParsers::fetchOverview(*client, 60, 365, overview), Outcome::OK);
  // tz is JavaScript getTimezoneOffset: UTC+1 is -60.
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/overview?tz=-60&days=365");
  EXPECT_EQ(overview.anchorDay, 9793);
  EXPECT_EQ(overview.days, 365);
  EXPECT_EQ(overview.historyBytes, 46);
  EXPECT_EQ(overview.history[0], 0x03);
  EXPECT_EQ(overview.readingDays, 53u);
  EXPECT_EQ(overview.currentStreak, 2u);
  EXPECT_EQ(overview.longestStreak, 6u);
  EXPECT_EQ(overview.serverBooksFinished, 496u);
  EXPECT_EQ(overview.serverFinishedThisYear, 31u);
  EXPECT_EQ(overview.pagesRead, 142177u);
  EXPECT_EQ(overview.pageCountsPending, 0u);
  EXPECT_EQ(overview.seconds, 2880u);
  EXPECT_EQ(overview.sessions, 0u);
  EXPECT_EQ(overview.todaySeconds, 420u);
  EXPECT_EQ(overview.weekSeconds, 2880u);
}

TEST_F(StatsParsers, OverviewBoundsDaysAndTz) {
  statsParsers::Overview overview;
  for (int i = 0; i < 4; ++i) fakehttp::reply(200, fixture("overview.json"));
  EXPECT_EQ(statsParsers::fetchOverview(*client, -300, 0, overview), Outcome::OK);
  EXPECT_EQ(overview.days, 1);
  EXPECT_EQ(overview.historyBytes, 1);  // only the asked days are kept
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 3650, overview), Outcome::OK);
  EXPECT_EQ(statsParsers::fetchOverview(*client, 2000, 84, overview), Outcome::OK);
  EXPECT_EQ(overview.days, 84);
  EXPECT_EQ(overview.historyBytes, 11);
  EXPECT_EQ(statsParsers::fetchOverview(*client, -2000, 84, overview), Outcome::OK);
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/overview?tz=300&days=1");
  EXPECT_EQ(fakehttp::requests[1].url, std::string(BASE) + "/api/v1/stats/overview?tz=0&days=365");
  EXPECT_EQ(fakehttp::requests[2].url, std::string(BASE) + "/api/v1/stats/overview?tz=-840&days=84");
  EXPECT_EQ(fakehttp::requests[3].url, std::string(BASE) + "/api/v1/stats/overview?tz=720&days=84");
}

TEST_F(StatsParsers, OverviewAcceptsABookOrbitObjectButNotDeeperNesting) {
  fakehttp::reply(200, withField(fixture("overview.json"), "\"bookorbit\":{\"excluded_sessions\":1}"));
  fakehttp::reply(200, fixture("overview_too_deep.json"));
  statsParsers::Overview overview;
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 365, overview), Outcome::OK);
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 365, overview), Outcome::TRANSIENT);
  EXPECT_EQ(overview.anchorDay, -1);
  EXPECT_EQ(overview.serverBooksFinished, 0u);
}

TEST_F(StatsParsers, ActivityReadsBooksAndSkipsDays) {
  fakehttp::reply(200, fixture("activity.json"));
  statsParsers::Activity activity;
  ASSERT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::OK);
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/activity?tz=0");
  EXPECT_EQ(activity.pagesTotal, 1923u);
  ASSERT_EQ(activity.bookCount, 1);
  EXPECT_EQ(activity.booksTotal, 1);
  const auto& book = activity.books[0];
  EXPECT_STREQ(book.document, "0123456789abcdef0123456789abcdef");
  EXPECT_EQ(book.startedAt, 1790000000u);
  EXPECT_EQ(book.lastAt, 1790600000u);
  EXPECT_EQ(book.finishedAt, 1790600000u);
  EXPECT_EQ(book.percentageBp, 9970);
  EXPECT_EQ(book.pageCount, 400u);
  EXPECT_EQ(book.pagesRead, 399u);
  EXPECT_EQ(book.daysToFinish, 7);
}

TEST_F(StatsParsers, ActivityKeepsTheFirstBooksAndCountsEveryValidOne) {
  std::string books;
  for (int i = 0; i < 40; ++i) books += activityBook("book-" + std::to_string(i)) + ",";
  books += activityBook("a/b") + "," + activityBook("..") + ",7,{\"percentage\":1}";
  fakehttp::reply(200, "{\"books\":[" + books + "]}");
  statsParsers::Activity activity;
  ASSERT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::OK);
  EXPECT_EQ(activity.bookCount, statsParsers::MAX_ACTIVITY_BOOKS);
  EXPECT_EQ(activity.booksTotal, 40);
  EXPECT_STREQ(activity.books[31].document, "book-31");
  EXPECT_EQ(activity.books[0].percentageBp, 10000);
  EXPECT_EQ(activity.books[0].daysToFinish, -1);
}

TEST_F(StatsParsers, ActivityRejectsNestingPastItsLimit) {
  fakehttp::reply(200, fixture("activity_too_deep.json"));
  statsParsers::Activity activity;
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::TRANSIENT);
  EXPECT_EQ(activity.bookCount, 0);
}

TEST_F(StatsParsers, BodiesOf32KiBOrMoreAreNeverParsed) {
  const size_t limit = SyncRequest::BUFFER_SIZE;
  statsParsers::Activity activity;
  fakehttp::reply(200, padded(fixture("activity.json"), limit - 1));
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::OK);
  fakehttp::reply(200, padded(fixture("activity.json"), limit));
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::TRANSIENT);
  EXPECT_EQ(activity.bookCount, 0);
  statsParsers::BookActivity book;
  fakehttp::reply(200, padded(fixture("book_activity.json"), limit));
  EXPECT_EQ(statsParsers::fetchBookActivity(*client, BOOK, 0, book), Outcome::TRANSIENT);
  // Summary and overview have smaller caps.
  statsParsers::Summary summary;
  fakehttp::reply(200, padded(fixture("summary.json"), statsParsers::SUMMARY_MAX_BODY));
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::OK);
  fakehttp::reply(200, padded(fixture("summary.json"), statsParsers::SUMMARY_MAX_BODY + 1));
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::TRANSIENT);
  statsParsers::Overview overview;
  fakehttp::reply(200, padded(fixture("overview.json"), statsParsers::OVERVIEW_MAX_BODY));
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 365, overview), Outcome::OK);
  fakehttp::reply(200, padded(fixture("overview.json"), statsParsers::OVERVIEW_MAX_BODY + 1));
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 365, overview), Outcome::TRANSIENT);
}

TEST_F(StatsParsers, SummaryAndBookActivityRejectNestingPastTheirLimits) {
  fakehttp::reply(200, "{\"sessions\":1,\"seconds\":10,\"devices\":[{\"device_id\":\"A\"}]}");
  fakehttp::reply(200, "{\"sessions\":1,\"seconds\":10,\"devices\":[{\"device_id\":\"A\",\"x\":{}}]}");
  statsParsers::Summary summary;
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::OK);
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::TRANSIENT);
  const std::string book = std::string("{\"document\":\"") + BOOK + "\",\"days\":[{\"day\":\"2026-05-24\"";
  fakehttp::reply(200, book + "}]}");
  fakehttp::reply(200, book + ",\"x\":{}}]}");
  statsParsers::BookActivity activity;
  EXPECT_EQ(statsParsers::fetchBookActivity(*client, BOOK, 0, activity), Outcome::OK);
  EXPECT_EQ(statsParsers::fetchBookActivity(*client, BOOK, 0, activity), Outcome::TRANSIENT);
}

TEST_F(StatsParsers, ParsedHeapStaysWithinTheBudget) {
  // About 30 KB of empty books: under the body cap, but the filter keeps every entry.
  std::string books = "{\"books\":[{}";
  while (books.size() < statsParsers::ACTIVITY_MAX_BODY - 8) books += ",{}";
  books += "]}";
  ASSERT_LT(books.size(), statsParsers::ACTIVITY_MAX_BODY);
  fakehttp::reply(200, books);
  statsParsers::Activity activity;
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::TRANSIENT);
  EXPECT_EQ(activity.booksTotal, 0);
  // A full list of the longest documented entries still fits.
  const std::string entry = fixture("activity.json").substr(fixture("activity.json").find("{\"document\""));
  const std::string fullBook = entry.substr(0, entry.find('}') + 1);
  std::string full = "{\"books\":[";
  for (size_t i = 0; i < statsParsers::MAX_ACTIVITY_BOOKS; ++i) {
    std::string book = fullBook;
    book.replace(book.find("0123456789abcdef0123456789abcdef"), 32, std::string(62, 'b') + std::to_string(10 + i));
    full += (i ? "," : "") + book;
  }
  full += "]}";
  fakehttp::reply(200, full);
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::OK);
  EXPECT_EQ(activity.bookCount, statsParsers::MAX_ACTIVITY_BOOKS);
  EXPECT_EQ(activity.books[31].daysToFinish, 7);
}

TEST_F(StatsParsers, MalformedAndIncompleteBodiesAreTransientAndClearTheResult) {
  statsParsers::Summary summary;
  memset(&summary, 0xAB, sizeof(summary));
  fakehttp::reply(200, fixture("summary_malformed.json"));
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::TRANSIENT);
  EXPECT_EQ(summary.sessions, 0u);
  EXPECT_EQ(summary.deviceCount, 0);
  memset(&summary, 0xAB, sizeof(summary));
  fakehttp::reply(200, fixture("summary_missing_seconds.json"));
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::TRANSIENT);
  EXPECT_EQ(summary.sessions, 0u);
  EXPECT_EQ(summary.anchorDay, -1);
  fakehttp::reply(200, "{\"sessions\":1,\"seconds\":\"10\"}");
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::TRANSIENT);
  fakehttp::reply(200, "[1,2]");
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::TRANSIENT);

  statsParsers::Overview overview;
  fakehttp::reply(200, fixture("overview_missing_anchor_day.json"));
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 365, overview), Outcome::TRANSIENT);
  EXPECT_EQ(overview.readingDays, 0u);

  statsParsers::Activity activity;
  fakehttp::reply(200, fixture("activity_missing_books.json"));
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::TRANSIENT);
  EXPECT_EQ(activity.pagesTotal, 0u);

  statsParsers::BookActivity book;
  fakehttp::reply(200, fixture("book_activity_missing_document.json"));
  EXPECT_EQ(statsParsers::fetchBookActivity(*client, BOOK, 0, book), Outcome::TRANSIENT);
  EXPECT_EQ(book.dayCount, 0);
  EXPECT_EQ(book.book.pageCount, 0u);
}

TEST_F(StatsParsers, BookActivityReadsTheDocumentedFields) {
  fakehttp::reply(200, fixture("book_activity.json"));
  statsParsers::BookActivity activity;
  ASSERT_EQ(statsParsers::fetchBookActivity(*client, BOOK, -120, activity), Outcome::OK);
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/books/" + BOOK + "/activity?tz=120");
  EXPECT_STREQ(activity.book.document, BOOK);
  EXPECT_EQ(activity.book.startedAt, 1779616800u);
  EXPECT_EQ(activity.book.lastAt, 1782900000u);
  EXPECT_EQ(activity.book.finishedAt, 0u);
  EXPECT_EQ(activity.book.percentageBp, 3000);
  EXPECT_EQ(activity.book.pageCount, 400u);
  EXPECT_EQ(activity.book.pagesRead, 120u);
  EXPECT_EQ(activity.book.daysToFinish, -1);
  EXPECT_FALSE(activity.completed);
  EXPECT_FALSE(activity.startManual);
  EXPECT_FALSE(activity.finishManual);
  ASSERT_EQ(activity.dayCount, 2);
  EXPECT_EQ(activity.daysTotal, 2);
  EXPECT_EQ(activity.totalSeconds, 600u);
  EXPECT_EQ(activity.days[0].day, 9640);  // 2026-05-24
  EXPECT_EQ(activity.days[0].syncs, 1u);
  EXPECT_EQ(activity.days[0].fromBp, 500);
  EXPECT_EQ(activity.days[0].toBp, 500);
  EXPECT_EQ(activity.days[1].day, 9792);  // 2026-10-23
  EXPECT_EQ(activity.days[1].seconds, 600u);
}

TEST_F(StatsParsers, BookActivityCapsDaysAndSkipsBadDates) {
  std::string days;
  for (int i = 0; i < 70; ++i) days += "{\"day\":\"2024-02-29\",\"seconds\":10},";
  days += "{\"day\":\"2023-02-29\",\"seconds\":5},{\"day\":\"1999-12-31\"},{\"day\":\"2024-13-01\"},{\"day\":7},";
  days += "{\"day\":\"2000-01-01\",\"seconds\":1},{\"day\":\"2099-12-31\",\"seconds\":1}";
  fakehttp::reply(200, std::string("{\"document\":\"") + BOOK + "\",\"days\":[" + days + "]}");
  statsParsers::BookActivity activity;
  ASSERT_EQ(statsParsers::fetchBookActivity(*client, BOOK, 0, activity), Outcome::OK);
  EXPECT_EQ(activity.dayCount, statsParsers::MAX_BOOK_DAYS);
  EXPECT_EQ(activity.daysTotal, 72);
  EXPECT_EQ(activity.totalSeconds, 702u);
  EXPECT_EQ(activity.days[0].day, 8825);  // 2024-02-29
}

TEST_F(StatsParsers, BookActivityRefusesKeysThatAreNotServerDocuments) {
  statsParsers::BookActivity activity;
  const std::string tooLong(65, 'a');
  for (const char* document :
       {static_cast<const char*>(nullptr), "", ".", "..", "a/b", "a?b", "a b", tooLong.c_str()}) {
    EXPECT_EQ(statsParsers::fetchBookActivity(*client, document, 0, activity), Outcome::TRANSIENT);
  }
  EXPECT_TRUE(fakehttp::requests.empty());
  const std::string longest(64, 'a');
  fakehttp::reply(200, "{\"document\":\"" + longest + "\"}");
  EXPECT_EQ(statsParsers::fetchBookActivity(*client, longest.c_str(), 0, activity), Outcome::OK);
  EXPECT_EQ(std::string(activity.book.document), longest);
}

TEST_F(StatsParsers, StatusOutcomesPassThrough) {
  statsParsers::BookActivity book;
  fakehttp::reply(404, "");
  EXPECT_EQ(statsParsers::fetchBookActivity(*client, BOOK, 0, book), Outcome::NOT_FOUND);
  statsParsers::Summary summary;
  fakehttp::reply(401, fixture("../auth/unauthorized.json"));
  EXPECT_EQ(statsParsers::fetchSummary(*client, summary), Outcome::SIGN_IN_FAILED);
  fakehttp::reply(404, "");
  statsParsers::Overview overview;
  EXPECT_EQ(statsParsers::fetchOverview(*client, 0, 365, overview), Outcome::UNSUPPORTED);
  fakehttp::reply(503, "");
  statsParsers::Activity activity;
  EXPECT_EQ(statsParsers::fetchActivity(*client, 0, activity), Outcome::TRANSIENT);

  fakehttp::reset();
  StatsSyncClient closed(*sync, false, StatsSyncClient::Mode::REFRESH);
  EXPECT_EQ(statsParsers::fetchSummary(closed, summary), Outcome::NOT_OFFERED);
  EXPECT_TRUE(fakehttp::requests.empty());
}

TEST_F(StatsParsers, DeviceStatsReadsTheDocumentedFields) {
  fakehttp::reply(200, fixture("device_stats.json"));
  statsParsers::DeviceStats stats;
  ASSERT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 123, stats), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(fakehttp::requests[0].method, "GET");
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/global?device_id=A1B2C3D4&since=123");
  EXPECT_STREQ(stats.device.id, "A1B2C3D4");
  EXPECT_STREQ(stats.device.name, "CrossInk");
  EXPECT_EQ(stats.device.updatedAt, 1752345678u);
  EXPECT_EQ(stats.sessions, 312u);
  EXPECT_EQ(stats.seconds, 184300u);
  EXPECT_EQ(stats.pages, 9120u);
  EXPECT_EQ(stats.serverCompleted, 14u);
  EXPECT_EQ(stats.tod[0], 1200u);
  EXPECT_EQ(stats.tod[1], 84000u);
  EXPECT_EQ(stats.tod[2], 60100u);
  EXPECT_EQ(stats.tod[3], 39000u);
  EXPECT_EQ(stats.dow[0], 8000u);
  EXPECT_EQ(stats.dow[5], 60000u);
  EXPECT_EQ(stats.dow[6], 77300u);
  // 2026-06-03 is the newest valid day. The same day twice keeps the larger value; 2026-03-11 is
  // 84 days back and dropped; 2026-13-01 is skipped.
  EXPECT_EQ(stats.lastDay, 9650);
  EXPECT_EQ(stats.daySeconds[0], 900u);
  EXPECT_EQ(stats.daySeconds[1], 1500u);
  EXPECT_EQ(stats.daySeconds[83], 600u);
  for (size_t i = 2; i < 83; i++) EXPECT_EQ(stats.daySeconds[i], 0u) << i;
}

TEST_F(StatsParsers, DeviceStatsSendsSinceOnlyWhenSet) {
  statsParsers::DeviceStats stats;
  fakehttp::reply(200, fixture("device_stats.json"));
  ASSERT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(fakehttp::requests[0].url, std::string(BASE) + "/api/v1/stats/global?device_id=A1B2C3D4");
}

TEST_F(StatsParsers, DeviceStatsPercentEncodesTheId) {
  statsParsers::DeviceStats stats;
  fakehttp::reply(404, "");
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "connector:bookorbit", 5, stats), Outcome::NOT_FOUND);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(fakehttp::requests[0].url,
            std::string(BASE) + "/api/v1/stats/global?device_id=connector%3Abookorbit&since=5");
}

TEST_F(StatsParsers, DeviceStatsWithoutTheDeviceIsNotFound) {
  statsParsers::DeviceStats stats;
  memset(&stats, 0xAB, sizeof(stats));
  fakehttp::reply(200, fixture("device_stats_empty.json"));
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::NOT_FOUND);
  EXPECT_EQ(stats.seconds, 0u);
  EXPECT_EQ(stats.device.id[0], '\0');
  EXPECT_EQ(stats.lastDay, StatsMath::NO_DAY);
  memset(&stats, 0xAB, sizeof(stats));
  fakehttp::reply(200, fixture("device_stats_other_device.json"));
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::NOT_FOUND);
  EXPECT_EQ(stats.seconds, 0u);
  EXPECT_EQ(stats.device.id[0], '\0');
  EXPECT_EQ(stats.lastDay, StatsMath::NO_DAY);
}

TEST_F(StatsParsers, DeviceStatsMissingARequiredFieldIsTransient) {
  statsParsers::DeviceStats stats;
  memset(&stats, 0xAB, sizeof(stats));
  fakehttp::reply(200, fixture("device_stats_missing_seconds.json"));
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::TRANSIENT);
  EXPECT_EQ(stats.sessions, 0u);
  EXPECT_EQ(stats.seconds, 0u);
  EXPECT_EQ(stats.device.id[0], '\0');
  EXPECT_EQ(stats.lastDay, StatsMath::NO_DAY);
}

TEST_F(StatsParsers, DeviceStatsBodiesOf32KiBOrMoreAreNeverParsed) {
  const size_t limit = SyncRequest::BUFFER_SIZE;
  statsParsers::DeviceStats stats;
  fakehttp::reply(200, padded(fixture("device_stats.json"), limit - 1));
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::OK);
  memset(&stats, 0xAB, sizeof(stats));
  fakehttp::reply(200, padded(fixture("device_stats.json"), limit));
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::TRANSIENT);
  EXPECT_EQ(stats.seconds, 0u);
  EXPECT_EQ(stats.lastDay, StatsMath::NO_DAY);
}

TEST_F(StatsParsers, DeviceStatsNotFoundSetsNoUnsupportedMark) {
  statsParsers::DeviceStats stats;
  fakehttp::reply(404, "");
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, "A1B2C3D4", 0, stats), Outcome::NOT_FOUND);
  EXPECT_EQ(StatsSyncClient::Unsupported::load(), 0);
  EXPECT_EQ(stats.seconds, 0u);
  EXPECT_EQ(stats.lastDay, StatsMath::NO_DAY);
}

TEST_F(StatsParsers, DeviceStatsRefusesIdsThatCannotBeServerIds) {
  statsParsers::DeviceStats stats;
  memset(&stats, 0xAB, sizeof(stats));
  const std::string tooLong(33, 'A');
  for (const char* id : {static_cast<const char*>(nullptr), "", tooLong.c_str()}) {
    EXPECT_EQ(statsParsers::fetchDeviceStats(*client, id, 0, stats), Outcome::TRANSIENT);
  }
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_EQ(stats.seconds, 0u);
  EXPECT_EQ(stats.lastDay, StatsMath::NO_DAY);
  // The longest id the struct holds goes out.
  const std::string longest(32, 'A');
  fakehttp::reply(404, "");
  EXPECT_EQ(statsParsers::fetchDeviceStats(*client, longest.c_str(), 0, stats), Outcome::NOT_FOUND);
  EXPECT_EQ(fakehttp::requests.size(), 1u);
}

}  // namespace
