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
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsNetSession.h"
#include "StatsParsers.h"
#include "StatsPull.h"
#include "StatsSyncClient.h"
#include "StatsUploader.h"
#include "UploadState.h"
#include "sync/SyncRequest.h"

namespace {

using State = StatsPull::State;

constexpr int64_t DAY = 86400;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t DAY_1 = 9800;       // 2026-10-31
constexpr int32_t DAY_2 = 9801;       // 2026-11-01
const char* const DOC_A = "0123456789abcdef0123456789abcdef";
const char* const DOC_B = "fedcba9876543210fedcba9876543210";
const std::string BASE = "https://sync.test";
const std::string LOG = SessionLogReader::LOG_PATH;

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

// get/book_activity.json for another document.
std::string bookBody(const std::string& doc) {
  std::string body = fixture("get/book_activity.json");
  const std::string from = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
  body.replace(body.find(from), from.size(), doc);
  return body;
}

void append(const std::string& doc, const std::string& title, const int64_t start, const uint32_t secs) {
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + doc + "\",\"start\":" + std::to_string(start) +
                     ",\"secs\":" + std::to_string(secs) + ",\"tz\":0,\"from\":0,\"to\":100,\"title\":\"" + title +
                     "\",\"path\":\"/books/" + doc + ".epub\"}\n");
}

// Book A read on DAY_1, book B on DAY_2: B is the newest line and the most recent book.
void writeLog() {
  append(DOC_A, "Book A", EPOCH + DAY_1 * DAY + 8 * 3600, 600);
  append(DOC_B, "Book B", EPOCH + DAY_2 * DAY + 20 * 3600, 900);
}

// get/device_stats.json for another device and total time.
std::string deviceBody(const std::string& id, const std::string& seconds = "184300") {
  std::string body = fixture("get/device_stats.json");
  body.replace(body.find("A1B2C3D4"), 8, id);
  body.replace(body.find("184300"), 6, seconds);
  return body;
}

// get/summary.json listing exactly these devices.
std::string summaryBody(const std::vector<std::string>& ids) {
  std::string body = fixture("get/summary.json");
  body.resize(body.find("\"devices\""));
  body += "\"devices\": [";
  for (size_t i = 0; i < ids.size(); i++) {
    if (i) body += ",";
    body += "{\"device_id\": \"" + ids[i] + "\", \"device\": \"Reader\", \"updated_at\": 1752345678}";
  }
  return body + "]\n}";
}

// A 32-hex document hash, distinct for each n.
std::string docId(const size_t n) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032zx", n);
  return doc;
}

// One page of GET /api/v1/stats/books?device_id=, in the shape of crosspoint-sync docs/API.md at
// cbe191ee09907eab4ba8b565a20930b8db1526fa: one item per document, next null on the last page.
std::string deviceBooksBody(const std::string& id, const std::vector<std::string>& docs, const std::string& next = "") {
  std::string body = "{\"items\":[";
  for (size_t i = 0; i < docs.size(); i++) {
    if (i) body += ",";
    body += "{\"device_id\":\"" + id + "\",\"document\":\"" + docs[i] +
            "\",\"title\":\"T\",\"author\":null,\"filename\":\"t.epub\",\"language\":\"en\","
            "\"updated_at\":1761300000,\"stats\":{\"v\":5,\"sessions\":2,\"seconds\":600,\"pages\":10,"
            "\"daily\":[{\"date\":\"2026-10-23\",\"seconds\":600}]}}";
  }
  body += "],\"next\":" + (next.empty() ? std::string("null") : "\"" + next + "\"") + ",\"until\":1761300100}";
  return body;
}

// body padded with spaces to 32 KiB, the size the transport refuses; still valid JSON.
std::string padded32KiB(std::string body) {
  body.resize(32 * 1024, ' ');
  return body;
}

std::string deviceUrl(const std::string& id, const std::string& since = "1792656000") {
  return BASE + "/api/v1/stats/global?device_id=" + id + "&since=" + since;
}

std::string deviceBooksUrl(const std::string& id, const std::string& cursor = "") {
  return BASE + "/api/v1/stats/books?device_id=" + id + "&limit=8" + (cursor.empty() ? "" : "&cursor=" + cursor);
}

std::string probeUrl(const std::string& doc) { return BASE + "/api/v1/bookmarks/" + doc + "?cursor=0&limit=1"; }
std::string bookUrl(const std::string& doc) { return BASE + "/api/v1/stats/books/" + doc + "/activity?tz="; }

bool startsWith(const std::string& text, const std::string& prefix) { return text.rfind(prefix, 0) == 0; }

void replyProbe() { fakehttp::reply(200, fixture("auth/probe_offered.json")); }
// An older server stores nothing: readingSessionLog::upload sends one batch and stops.
void replySessions() { fakehttp::reply(200, "{}"); }
void replyAcks() {
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
}
// The summary, overview and activity, in refresh order.
void replyAccountGets(const std::string& summary) {
  fakehttp::reply(200, summary);
  fakehttp::reply(200, fixture("get/overview.json"));
  fakehttp::reply(200, fixture("get/activity.json"));
}
// The two per-book activity GETs: the last ones of a refresh.
void replyBookActivities() {
  fakehttp::reply(200, bookBody(DOC_B));
  fakehttp::reply(200, bookBody(DOC_A));
}
// The book rows of each device, one page each with these documents (none: an empty page).
void replyBookRows(const std::vector<std::string>& ids, const std::vector<std::string>& docs = {}) {
  for (const auto& id : ids) fakehttp::reply(200, deviceBooksBody(id, docs));
}
// The seven GETs, in refresh order: the account GETs, the snapshot and the book rows of the one
// device summary.json lists, then the book activities.
void replyGets() {
  replyAccountGets(fixture("get/summary.json"));
  fakehttp::reply(200, deviceBody("A1B2C3D4"));
  replyBookRows({"A1B2C3D4"});
  replyBookActivities();
}
// Probe, sessions, counters (first refresh only), account GETs and the snapshot of each device. The
// book rows of the devices and the book activities follow.
void replyThroughDevices(const std::vector<std::string>& ids, const bool firstRefresh) {
  replyProbe();
  replySessions();
  if (firstRefresh) replyAcks();
  replyAccountGets(summaryBody(ids));
  for (const auto& id : ids) fakehttp::reply(200, deviceBody(id));
}

State runRefresh() {
  SyncRequest sync;
  return StatsPull::refresh(sync);
}

// A first refresh that fills every section.
void fullRefresh() {
  replyProbe();
  replySessions();
  replyAcks();
  replyGets();
  ASSERT_EQ(runRefresh(), State::OK);
  ASSERT_TRUE(fakehttp::responses.empty());
  fakehttp::reset();
}

// A first refresh whose summary lists these devices, each answered with its own snapshot and one
// page of book rows with these documents.
void fullRefreshWithDevices(const std::vector<std::string>& ids, const std::vector<std::string>& docs = {}) {
  replyThroughDevices(ids, true);
  replyBookRows(ids, docs);
  replyBookActivities();
  ASSERT_EQ(runRefresh(), State::OK);
  ASSERT_TRUE(fakehttp::responses.empty());
  fakehttp::reset();
}

// The cached snapshot of one device; false when it has none.
bool loadDevice(const std::string& id, statsParsers::DeviceStats& out, uint32_t* at = nullptr) {
  StatsPull::Info info;
  if (!StatsPull::loadInfo(info)) return false;
  for (size_t i = 0; i < info.deviceCount; i++) {
    if (StatsPull::readDeviceStats(i, out, at) && id == out.device.id) return true;
  }
  return false;
}

// The cached book rows of one device; false when it has none.
bool loadDeviceBooks(const std::string& id, statsParsers::DeviceBooks& out, uint32_t* at = nullptr) {
  StatsPull::Info info;
  if (!StatsPull::loadInfo(info)) return false;
  for (size_t i = 0; i < info.deviceBookCount; i++) {
    if (StatsPull::readDeviceBooks(i, out, at) && id == out.deviceId) return true;
  }
  return false;
}

// Where the DEVICE_DAYS record of a cache file with one device's rows starts: after the DeviceBooks record.
size_t daysRecord(const std::string& bytes) {
  const size_t account = static_cast<uint8_t>(bytes[4]) | static_cast<size_t>(static_cast<uint8_t>(bytes[5])) << 8;
  constexpr size_t RH = StatsPull::RECORD_HEADER_SIZE;
  const size_t at = StatsPull::HEADER_SIZE + account + RH + sizeof(statsParsers::Summary) + RH +
                    sizeof(statsParsers::Overview) + RH + sizeof(statsParsers::Activity) + RH +
                    sizeof(statsParsers::DeviceStats) + RH + sizeof(statsParsers::DeviceBooks);
  return at < bytes.size() && bytes[at] == static_cast<char>(StatsPull::Kind::DEVICE_DAYS) ? at : std::string::npos;
}

uint8_t markBit(const StatsSyncClient::Endpoint endpoint) {
  return static_cast<uint8_t>(1u << static_cast<uint8_t>(endpoint));
}

class StatsPullTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::chipNow = 0;
    fake::now = 1800000000;
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
    fake::nextRandom = 0;
    fake::failReplace = false;
  }
};

TEST_F(StatsPullTest, EmptyLogSendsNothing) {
  EXPECT_EQ(StatsPull::state(), State::NO_SESSIONS);
  EXPECT_EQ(runRefresh(), State::NO_SESSIONS);
  // A log with no valid line counts as empty too.
  fake::add(LOG, "not json\n{\"doc\":\"xyz\"}\n");
  EXPECT_EQ(runRefresh(), State::NO_SESSIONS);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_FALSE(Storage.exists(StatsPull::PATH));
  EXPECT_EQ(StatsPull::state(), State::NO_SESSIONS);
}

TEST_F(StatsPullTest, NotSetUpAndKosyncSendNothing) {
  writeLog();
  syncCredentials.credentials = false;
  EXPECT_EQ(StatsPull::state(), State::NOT_SET_UP);
  EXPECT_EQ(runRefresh(), State::NOT_SET_UP);
  syncCredentials.credentials = true;
  syncCredentials.serverType = KOReaderServerType::KOSYNC;
  EXPECT_EQ(StatsPull::state(), State::UNSUPPORTED);
  EXPECT_EQ(runRefresh(), State::UNSUPPORTED);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_FALSE(Storage.exists(StatsPull::PATH));
}

TEST_F(StatsPullTest, NeverSyncedBeforeTheFirstRefresh) {
  writeLog();
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  statsParsers::Summary summary;
  EXPECT_FALSE(StatsPull::loadSummary(summary));
}

TEST_F(StatsPullTest, RefreshRunsProbeSessionsPutsThenGets) {
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  replyGets();
  EXPECT_EQ(runRefresh(), State::OK);

  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 11u);
  // The probe uses the newest log line's doc hash.
  EXPECT_EQ(r[0].method, "GET");
  EXPECT_EQ(r[0].url, probeUrl(DOC_B));
  EXPECT_EQ(r[1].method, "PUT");
  EXPECT_EQ(r[1].url, BASE + "/api/v1/stats/sessions");
  EXPECT_EQ(r[2].url, BASE + StatsUploader::GLOBAL_PATH);
  EXPECT_EQ(r[3].url, BASE + StatsUploader::BOOKS_PATH);
  EXPECT_EQ(r[4].url, BASE + "/api/v1/stats/summary");
  EXPECT_TRUE(startsWith(r[5].url, BASE + "/api/v1/stats/overview?tz=")) << r[5].url;
  EXPECT_NE(r[5].url.find("&days=365"), std::string::npos) << r[5].url;
  EXPECT_TRUE(startsWith(r[6].url, BASE + "/api/v1/stats/activity?tz=")) << r[6].url;
  // Then the snapshot of the other device the summary lists, asking for the last 85 days.
  EXPECT_EQ(r[7].url, deviceUrl("A1B2C3D4"));
  // Then that device's book rows.
  EXPECT_EQ(r[8].url, deviceBooksUrl("A1B2C3D4"));
  // Last, the per-book activity, most recently read book first.
  EXPECT_TRUE(startsWith(r[9].url, bookUrl(DOC_B))) << r[9].url;
  EXPECT_TRUE(startsWith(r[10].url, bookUrl(DOC_A))) << r[10].url;
  for (size_t i = 4; i < r.size(); i++) EXPECT_EQ(r[i].method, "GET") << i;
}

TEST_F(StatsPullTest, CacheReadsBackWhatTheGetsParsed) {
  writeLog();
  fullRefresh();

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
  EXPECT_EQ(info.refreshedAt, 1800000000u);
  EXPECT_EQ(info.syncedAt, 1800000000u);
  EXPECT_TRUE(info.hasSummary && info.hasOverview && info.hasActivity);
  EXPECT_EQ(info.summaryAt, 1800000000u);
  EXPECT_EQ(info.bookCount, 2u);
  EXPECT_EQ(StatsPull::state(), State::OK);

  // The same parsers, run on the same fixtures, give the bytes the cache must hold.
  syncCredentials = SyncCredentials{};
  SyncRequest sync;
  StatsSyncClient client(sync, true, StatsSyncClient::Mode::REFRESH);
  statsParsers::Summary expected;
  fakehttp::reply(200, fixture("get/summary.json"));
  ASSERT_EQ(statsParsers::fetchSummary(client, expected), StatsSyncClient::Outcome::OK);
  statsParsers::Summary summary;
  uint32_t at = 0;
  ASSERT_TRUE(StatsPull::loadSummary(summary, &at));
  EXPECT_EQ(at, 1800000000u);
  EXPECT_EQ(std::memcmp(&summary, &expected, sizeof(summary)), 0);
  EXPECT_EQ(summary.sessions, 402u);

  statsParsers::Overview overview;
  ASSERT_TRUE(StatsPull::loadOverview(overview));
  EXPECT_EQ(overview.readingDays, 53u);
  EXPECT_EQ(overview.longestStreak, 6u);
  auto activity = std::make_unique<statsParsers::Activity>();
  ASSERT_TRUE(StatsPull::loadActivity(*activity));
  EXPECT_EQ(activity->bookCount, 1u);
  EXPECT_STREQ(activity->books[0].document, DOC_A);

  auto book = std::make_unique<statsParsers::BookActivity>();
  ASSERT_TRUE(StatsPull::readBookActivity(0, *book));
  EXPECT_STREQ(book->book.document, DOC_B);
  ASSERT_TRUE(StatsPull::findBookActivity("0123456789ABCDEF0123456789ABCDEF", *book));
  EXPECT_STREQ(book->book.document, DOC_A);
  EXPECT_EQ(book->book.pageCount, 400u);
  EXPECT_FALSE(StatsPull::readBookActivity(2, *book));
  EXPECT_FALSE(StatsPull::findBookActivity("00000000000000000000000000000000", *book));
}

TEST_F(StatsPullTest, FailedGetKeepsOnlyItsOwnSection) {
  writeLog();
  fullRefresh();
  statsParsers::Summary before;
  ASSERT_TRUE(StatsPull::loadSummary(before));

  // No new reading: the counters PUTs are not sent again.
  fake::now += 3600;
  replyProbe();
  replySessions();
  fakehttp::reply(503, "");                                     // summary
  fakehttp::reply(200, fixture("get/overview.json"));           // overview
  fakehttp::reply(200, fixture("get/activity_too_deep.json"));  // activity: unusable
  fakehttp::reply(200, bookBody(DOC_B));                        // book B
  fakehttp::reply(-1);                                          // book A: no connection
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  EXPECT_EQ(fakehttp::requests.size(), 7u);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
  EXPECT_EQ(info.summaryAt, 1800000000u);  // kept from the first refresh
  EXPECT_EQ(info.overviewAt, 1800003600u);
  EXPECT_EQ(info.activityAt, 1800000000u);
  EXPECT_EQ(info.bookCount, 2u);
  statsParsers::Summary after;
  ASSERT_TRUE(StatsPull::loadSummary(after));
  EXPECT_EQ(std::memcmp(&before, &after, sizeof(after)), 0);
  auto activity = std::make_unique<statsParsers::Activity>();
  EXPECT_TRUE(StatsPull::loadActivity(*activity));
  auto book = std::make_unique<statsParsers::BookActivity>();
  uint32_t at = 0;
  ASSERT_TRUE(StatsPull::findBookActivity(DOC_B, *book, &at));
  EXPECT_EQ(at, 1800003600u);
  ASSERT_TRUE(StatsPull::findBookActivity(DOC_A, *book, &at));
  EXPECT_EQ(at, 1800000000u);
}

TEST_F(StatsPullTest, FailedRefreshKeepsTheCache) {
  writeLog();
  fullRefresh();
  const std::string sectionsBefore = fake::contents(StatsPull::PATH);

  fake::now += 60;
  fakehttp::reply(-1);  // probe: no connection
  fakehttp::reply(-1);  // its diagnosis: still none
  EXPECT_EQ(runRefresh(), State::FAILED);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::FAILED);
  EXPECT_EQ(info.refreshedAt, 1800000060u);
  EXPECT_EQ(info.syncedAt, 1800000000u);
  EXPECT_TRUE(info.hasSummary && info.hasOverview && info.hasActivity);
  EXPECT_EQ(info.bookCount, 2u);
  EXPECT_EQ(StatsPull::state(), State::FAILED);
  // Only the STATE record changed.
  const std::string after = fake::contents(StatsPull::PATH);
  ASSERT_EQ(after.size(), sectionsBefore.size());
  const size_t stateAt = after.size() - StatsPull::RECORD_HEADER_SIZE - StatsPull::STATE_SIZE;
  EXPECT_EQ(after.substr(0, stateAt), sectionsBefore.substr(0, stateAt));

  // Every GET failing is FAILED as well, and keeps every section. Two failures in a row stop
  // the rest.
  fakehttp::reset();
  replyProbe();
  replySessions();
  fakehttp::reply(500, "");
  fakehttp::reply(500, "");
  EXPECT_EQ(runRefresh(), State::FAILED);
  EXPECT_EQ(fakehttp::requests.size(), 4u);
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_TRUE(info.hasSummary && info.hasOverview && info.hasActivity);
  EXPECT_EQ(info.bookCount, 2u);
}

TEST_F(StatsPullTest, TimeoutsStopTheRemainingGets) {
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  // No answers left: every further request fails as with no connection.
  EXPECT_EQ(runRefresh(), State::FAILED);
  ASSERT_EQ(fakehttp::requests.size(), 6u);
  EXPECT_TRUE(startsWith(fakehttp::requests[5].url, BASE + "/api/v1/stats/overview?tz="));
}

TEST_F(StatsPullTest, NewestLineFoundBehindALongInvalidTail) {
  writeLog();
  std::string tail;
  while (tail.size() < 3 * SessionLogReader::MAX_LINE) tail += "{\"doc\":\"not-a-doc\",\"start\":1}\n";
  fake::add(LOG, fake::contents(LOG) + tail);
  EXPECT_EQ(StatsPull::precheck(), State::OK);
  fakehttp::reply(-1);
  fakehttp::reply(-1);
  EXPECT_EQ(runRefresh(), State::FAILED);
  ASSERT_FALSE(fakehttp::requests.empty());
  EXPECT_EQ(fakehttp::requests[0].url, probeUrl(DOC_B));
}

TEST_F(StatsPullTest, ProbeFailureStates) {
  writeLog();
  fakehttp::reply(401, fixture("auth/unauthorized.json"));
  fakehttp::reply(401, fixture("auth/unauthorized.json"));
  EXPECT_EQ(runRefresh(), State::SIGN_IN_FAILED);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(fakehttp::requests[1].url, probeUrl(DOC_B));
  EXPECT_EQ(StatsPull::state(), State::SIGN_IN_FAILED);

  fakehttp::reset();
  fakehttp::reply(404, "");
  fakehttp::reply(404, "");
  EXPECT_EQ(runRefresh(), State::UNSUPPORTED);
  EXPECT_EQ(StatsPull::state(), State::UNSUPPORTED);

  // A server that answers without the delta protocol does not offer the extensions.
  fakehttp::reset();
  fakehttp::reply(200, "{\"sync_version\": 1}");
  fakehttp::reply(200, "{\"sync_version\": 1}");
  EXPECT_EQ(runRefresh(), State::UNSUPPORTED);

  fakehttp::reset();
  fakehttp::reply(502, "");
  fakehttp::reply(502, "");
  EXPECT_EQ(runRefresh(), State::FAILED);
  // No stats data went to a server that did not offer the extensions.
  for (const auto& r : fakehttp::requests) EXPECT_EQ(r.method, "GET");

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_FALSE(info.hasSummary);
  EXPECT_EQ(info.syncedAt, 0u);
}

TEST_F(StatsPullTest, SignInFailureDuringUploadStopsBeforeGets) {
  writeLog();
  replyProbe();
  fakehttp::reply(401, fixture("auth/unauthorized.json"));  // sessions
  fakehttp::reply(401, fixture("auth/unauthorized.json"));  // counters/global
  EXPECT_EQ(runRefresh(), State::SIGN_IN_FAILED);
  EXPECT_EQ(fakehttp::requests.size(), 3u);
  for (const auto& r : fakehttp::requests) EXPECT_EQ(r.url.find("/api/v1/stats/summary"), std::string::npos);
  EXPECT_EQ(StatsPull::state(), State::SIGN_IN_FAILED);
}

TEST_F(StatsPullTest, SignInFailureDuringGetsStopsThem) {
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  fakehttp::reply(401, fixture("auth/unauthorized.json"));  // summary
  EXPECT_EQ(runRefresh(), State::SIGN_IN_FAILED);
  EXPECT_EQ(fakehttp::requests.size(), 5u);
}

TEST_F(StatsPullTest, EveryAccountGetMissingIsUnsupported) {
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  for (int i = 0; i < 5; i++) fakehttp::reply(404, "");
  EXPECT_EQ(runRefresh(), State::UNSUPPORTED);
  EXPECT_EQ(StatsPull::state(), State::UNSUPPORTED);
  const uint8_t marks = StatsSyncClient::Unsupported::load();
  EXPECT_TRUE(marks & markBit(StatsSyncClient::Endpoint::SUMMARY));
  EXPECT_TRUE(marks & markBit(StatsSyncClient::Endpoint::ACTIVITY));
  // A 404 for a book means the server does not know it: never marked.
  EXPECT_FALSE(marks & markBit(StatsSyncClient::Endpoint::BOOK_ACTIVITY));
}

TEST_F(StatsPullTest, RefreshRetriesMarkedEndpointsAndSleepSyncSkipsThem) {
  writeLog();
  StatsSyncClient::Unsupported::save(markBit(StatsSyncClient::Endpoint::COUNTERS_GLOBAL) |
                                     markBit(StatsSyncClient::Endpoint::SUMMARY));
  // Sleep sync sends nothing to a marked endpoint.
  {
    fakehttp::reply(200, fixture("auth/counters_ack.json"));  // counters/books only
    SyncRequest sync;
    StatsUploader::uploadAfterSessions(sync);
    ASSERT_EQ(fakehttp::requests.size(), 1u);
    EXPECT_EQ(fakehttp::requests[0].url, BASE + StatsUploader::BOOKS_PATH);
  }
  fakehttp::reset();
  // Refresh tries them again; their success clears the marks.
  replyProbe();
  replySessions();
  fakehttp::reply(200, fixture("auth/counters_ack.json"));  // counters/global
  replyGets();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_EQ(fakehttp::requests[2].url, BASE + StatsUploader::GLOBAL_PATH);
  EXPECT_EQ(fakehttp::requests[3].url, BASE + "/api/v1/stats/summary");
  EXPECT_EQ(StatsSyncClient::Unsupported::load(), 0);
}

TEST_F(StatsPullTest, SleepSyncHookSendsNoStatsGet) {
  writeLog();
  replyAcks();
  SyncRequest sync;
  StatsNetSession::afterSessions(sync);

  // Only the two counter uploads; no GET at all, and nothing cached.
  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 2u);
  EXPECT_EQ(r[0].method, "PUT");
  EXPECT_EQ(r[0].url, BASE + StatsUploader::GLOBAL_PATH);
  EXPECT_EQ(r[1].method, "PUT");
  EXPECT_EQ(r[1].url, BASE + StatsUploader::BOOKS_PATH);
  for (const auto& req : r) EXPECT_NE(req.method, "GET") << req.url;
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);
  EXPECT_FALSE(Storage.exists(StatsPull::PATH));
}

TEST_F(StatsPullTest, ManualSyncHookAlsoDownloadsTheStats) {
  writeLog();
  replyAcks();   // the hook's own uploads
  replyProbe();  // then the refresh
  replySessions();
  replyGets();
  {
    StatsNetSession::ManualSyncScope scope;
    SyncRequest sync;
    StatsNetSession::afterSessions(sync);
  }
  EXPECT_TRUE(fakehttp::responses.empty());

  const auto& r = fakehttp::requests;
  ASSERT_GE(r.size(), 9u);
  EXPECT_EQ(r[0].url, BASE + StatsUploader::GLOBAL_PATH);
  EXPECT_EQ(r[1].url, BASE + StatsUploader::BOOKS_PATH);
  size_t summary = 0, overview = 0, activity = 0;
  for (size_t i = 2; i < r.size(); i++) {
    if (r[i].url == BASE + "/api/v1/stats/summary") summary = i;
    if (startsWith(r[i].url, BASE + "/api/v1/stats/overview?tz=")) overview = i;
    if (startsWith(r[i].url, BASE + "/api/v1/stats/activity?tz=")) activity = i;
  }
  EXPECT_GT(summary, 1u);
  EXPECT_GT(overview, summary);
  EXPECT_GT(activity, overview);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
  EXPECT_TRUE(info.hasSummary && info.hasOverview && info.hasActivity);
  EXPECT_EQ(info.summaryAt, 1800000000u);
}

TEST_F(StatsPullTest, ManualSyncScopeEndsWithItsLifetime) {
  EXPECT_FALSE(StatsNetSession::ManualSyncScope::active());
  {
    StatsNetSession::ManualSyncScope outer;
    EXPECT_TRUE(StatsNetSession::ManualSyncScope::active());
    {
      StatsNetSession::ManualSyncScope inner;
      EXPECT_TRUE(StatsNetSession::ManualSyncScope::active());
    }
    // The outer scope still holds it.
    EXPECT_TRUE(StatsNetSession::ManualSyncScope::active());
  }
  EXPECT_FALSE(StatsNetSession::ManualSyncScope::active());

  writeLog();
  replyAcks();
  SyncRequest sync;
  StatsNetSession::afterSessions(sync);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  for (const auto& req : fakehttp::requests) EXPECT_EQ(req.method, "PUT") << req.url;
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
}

TEST_F(StatsPullTest, UnknownBookIsDropped) {
  writeLog();
  fullRefresh();
  replyProbe();
  replySessions();
  fakehttp::reply(200, fixture("get/summary.json"));
  fakehttp::reply(200, fixture("get/overview.json"));
  fakehttp::reply(200, fixture("get/activity.json"));
  fakehttp::reply(200, deviceBody("A1B2C3D4"));
  replyBookRows({"A1B2C3D4"});
  fakehttp::reply(404, "");  // book B: unknown to the server
  fakehttp::reply(200, bookBody(DOC_A));
  EXPECT_EQ(runRefresh(), State::OK);
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.bookCount, 1u);
  auto book = std::make_unique<statsParsers::BookActivity>();
  EXPECT_FALSE(StatsPull::findBookActivity(DOC_B, *book));
  EXPECT_TRUE(StatsPull::findBookActivity(DOC_A, *book));
}

TEST_F(StatsPullTest, UnreadableLocalCacheKeepsTheBooks) {
  writeLog();
  fullRefresh();
  // The local stats cache is gone and its rebuild cannot be written: no book list to ask for.
  fake::files.erase(StatsCache::PATH);
  fake::failReplace = true;
  replyProbe();
  replySessions();
  fakehttp::reply(200, fixture("get/summary.json"));
  fakehttp::reply(200, fixture("get/overview.json"));
  fakehttp::reply(200, fixture("get/activity.json"));
  fakehttp::reply(200, deviceBody("A1B2C3D4"));
  replyBookRows({"A1B2C3D4"});
  EXPECT_EQ(runRefresh(), State::OK);
  ASSERT_FALSE(Storage.exists(StatsCache::PATH));
  EXPECT_TRUE(fakehttp::responses.empty());
  // No book GETs, but the device snapshot and its book rows are still fetched.
  EXPECT_EQ(fakehttp::requests.size(), 7u);
  EXPECT_EQ(fakehttp::requests[5].url, deviceUrl("A1B2C3D4", "1792656000"));
  EXPECT_EQ(fakehttp::requests[6].url, deviceBooksUrl("A1B2C3D4"));
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.bookCount, 2u);
  auto book = std::make_unique<statsParsers::BookActivity>();
  EXPECT_TRUE(StatsPull::findBookActivity(DOC_A, *book));
  EXPECT_TRUE(StatsPull::findBookActivity(DOC_B, *book));
}

TEST_F(StatsPullTest, OtherVersionReadsAsNoCacheAndIsRebuilt) {
  writeLog();
  fullRefresh();
  std::string bytes = fake::contents(StatsPull::PATH);
  bytes[0] = static_cast<char>(StatsPull::VERSION + 1);
  fake::add(StatsPull::PATH, bytes);
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  statsParsers::Summary summary;
  EXPECT_FALSE(StatsPull::loadSummary(summary));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);

  // Nothing of the old file is carried over: with every GET failing no section is cached.
  replyProbe();
  replySessions();
  for (int i = 0; i < 5; i++) fakehttp::reply(500, "");
  EXPECT_EQ(runRefresh(), State::FAILED);
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(fake::contents(StatsPull::PATH)[0], static_cast<char>(StatsPull::VERSION));
  EXPECT_FALSE(info.hasSummary || info.hasOverview || info.hasActivity);
  EXPECT_EQ(info.bookCount, 0u);
  EXPECT_EQ(info.syncedAt, 0u);
}

TEST_F(StatsPullTest, VersionOneReadsAsNoCache) {
  writeLog();
  fullRefresh();
  std::string bytes = fake::contents(StatsPull::PATH);
  ASSERT_EQ(bytes[0], static_cast<char>(StatsPull::VERSION));
  bytes[0] = 1;  // before DEVICE records existed
  fake::add(StatsPull::PATH, bytes);
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  statsParsers::DeviceStats device;
  EXPECT_FALSE(StatsPull::readDeviceStats(0, device));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);
}

TEST_F(StatsPullTest, OldVersionTwoCacheReadsAsNoCache) {
  writeLog();
  fullRefresh();
  std::string bytes = fake::contents(StatsPull::PATH);
  ASSERT_EQ(bytes[0], static_cast<char>(StatsPull::VERSION));
  bytes[0] = 2;  // before DEVICE_BOOKS records existed
  fake::add(StatsPull::PATH, bytes);
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  EXPECT_FALSE(StatsPull::readDeviceBooks(0, *rows));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);
}

TEST_F(StatsPullTest, VersionThreeCacheIsIgnoredAndRebuilt) {
  writeLog();
  fullRefreshWithDevices({"DEV00001"}, {DOC_A, DOC_B});
  // The file as version 3 wrote it: DEVICE_BOOKS payloads of 2,596 bytes, 80 a row, without texts.
  constexpr size_t OLD_ROWS = 2596;
  const std::string bytes = fake::contents(StatsPull::PATH);
  const auto u16 = [&bytes](const size_t p) {
    return static_cast<size_t>(static_cast<uint8_t>(bytes[p]) | static_cast<uint8_t>(bytes[p + 1]) << 8);
  };
  size_t at = StatsPull::HEADER_SIZE + u16(4);
  std::string old = bytes.substr(0, at);
  old[0] = 3;
  bool rowsFound = false;
  while (at < bytes.size()) {
    size_t size = 0;
    switch (static_cast<StatsPull::Kind>(bytes[at])) {
      case StatsPull::Kind::SUMMARY:
        size = sizeof(statsParsers::Summary);
        break;
      case StatsPull::Kind::OVERVIEW:
        size = sizeof(statsParsers::Overview);
        break;
      case StatsPull::Kind::ACTIVITY:
        size = sizeof(statsParsers::Activity);
        break;
      case StatsPull::Kind::BOOK_ACTIVITY:
        size = sizeof(statsParsers::BookActivity);
        break;
      case StatsPull::Kind::STATE:
        size = StatsPull::STATE_SIZE;
        break;
      case StatsPull::Kind::DEVICE:
        size = sizeof(statsParsers::DeviceStats);
        break;
      case StatsPull::Kind::DEVICE_BOOKS:
        size = sizeof(statsParsers::DeviceBooks);
        break;
      case StatsPull::Kind::DEVICE_DAYS:  // version 3 had none
        at += StatsPull::RECORD_HEADER_SIZE + sizeof(statsParsers::DeviceDays);
        continue;
    }
    ASSERT_GT(size, 0u);
    std::string payload = bytes.substr(at + StatsPull::RECORD_HEADER_SIZE, size);
    std::string header = bytes.substr(at, StatsPull::RECORD_HEADER_SIZE);
    if (static_cast<StatsPull::Kind>(bytes[at]) == StatsPull::Kind::DEVICE_BOOKS) {
      rowsFound = true;
      payload.resize(OLD_ROWS);
      uint32_t hash = 2166136261u;
      for (const char c : payload) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
      for (int i = 0; i < 4; i++) header[8 + i] = static_cast<char>(hash >> (8 * i));
    }
    old += header + payload;
    at += StatsPull::RECORD_HEADER_SIZE + size;
  }
  ASSERT_TRUE(rowsFound);
  fake::add(StatsPull::PATH, old);

  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  EXPECT_FALSE(StatsPull::readDeviceBooks(0, *rows));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);

  replyThroughDevices({"DEV00001"}, false);
  replyBookRows({"DEV00001"}, {DOC_A, DOC_B});
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  EXPECT_EQ(fake::contents(StatsPull::PATH), bytes);
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows));
  EXPECT_STREQ(rows->books[0].title, "T");
}

TEST_F(StatsPullTest, VersionFourCacheIsIgnoredUntilTheNextSync) {
  writeLog();
  fullRefreshWithDevices({"DEV00001"}, {DOC_A, DOC_B});
  const std::string bytes = fake::contents(StatsPull::PATH);
  const std::string log = fake::contents(LOG);
  const std::string upload = fake::contents(UploadState::PATH);
  // Version 4 had the same records without DEVICE_DAYS.
  StatsPull::Info info;
  const size_t days = daysRecord(bytes);
  ASSERT_NE(days, std::string::npos);
  std::string old = bytes.substr(0, days) + bytes.substr(days + StatsPull::DEVICE_DAYS_BYTES);
  // The same bytes under this version do not read either: rows never come without their days.
  fake::add(StatsPull::PATH, old);
  EXPECT_FALSE(StatsPull::loadInfo(info));
  old[0] = 4;
  fake::add(StatsPull::PATH, old);
  EXPECT_FALSE(StatsPull::loadInfo(info));
  statsParsers::DeviceDays cached;
  EXPECT_FALSE(StatsPull::readDeviceDays(0, cached));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);
  EXPECT_EQ(fake::contents(StatsPull::PATH), old);

  replyThroughDevices({"DEV00001"}, false);
  replyBookRows({"DEV00001"}, {DOC_A, DOC_B});
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_EQ(fake::contents(StatsPull::PATH), bytes);
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH), upload);  // holds counter_id
}

TEST_F(StatsPullTest, CacheHoldsTheDaysOfEachDevicesBooks) {
  writeLog();
  fullRefreshWithDevices({"DEV00001", "DEV00002"}, {DOC_A, DOC_B});
  statsParsers::DeviceDays days;
  for (size_t i = 0; i < 2; i++) {
    ASSERT_TRUE(StatsPull::readDeviceDays(i, days)) << i;
    EXPECT_STREQ(days.deviceId, i == 0 ? "DEV00001" : "DEV00002");
    EXPECT_EQ(days.newestDay, DAY_1 - 8);  // 2026-10-23
    EXPECT_EQ(days.cutDay, StatsMath::NO_DAY);
    ASSERT_EQ(days.count, 2u);
    for (uint8_t b = 0; b < 2; b++) {
      EXPECT_EQ(days.days[b].book, b);
      EXPECT_EQ(days.days[b].ago, 0u);
      EXPECT_EQ(days.days[b].seconds, 600u);
    }
  }
  EXPECT_FALSE(StatsPull::readDeviceDays(2, days));
  EXPECT_EQ(days.count, 0u);
}

TEST_F(StatsPullTest, AFailedPageKeepsTheOldRowsAndTheirDays) {
  writeLog();
  fullRefreshWithDevices({"DEV00001", "DEV00002"}, {DOC_A, DOC_B});
  replyThroughDevices({"DEV00001", "DEV00002"}, false);
  // The first page of DEV00001 is good, its second fails; DEV00002 answers with one book.
  fakehttp::reply(200, deviceBooksBody("DEV00001", {docId(7)}, "next"));
  fakehttp::reply(500, "");
  replyBookRows({"DEV00002"}, {DOC_B});
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  statsParsers::DeviceDays days;
  ASSERT_TRUE(StatsPull::readDeviceDays(0, days));
  EXPECT_STREQ(days.deviceId, "DEV00001");
  EXPECT_EQ(days.count, 2u);
  ASSERT_TRUE(StatsPull::readDeviceDays(1, days));
  EXPECT_STREQ(days.deviceId, "DEV00002");
  EXPECT_EQ(days.count, 1u);
}

TEST_F(StatsPullTest, DamagedDaysReadAsNotCached) {
  writeLog();
  fullRefreshWithDevices({"DEV00001"}, {DOC_A});
  std::string bytes = fake::contents(StatsPull::PATH);
  bytes[daysRecord(bytes) + StatsPull::RECORD_HEADER_SIZE + offsetof(statsParsers::DeviceDays, days)] ^= 1;
  fake::add(StatsPull::PATH, bytes);
  statsParsers::DeviceDays days;
  EXPECT_FALSE(StatsPull::readDeviceDays(0, days));
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  EXPECT_TRUE(StatsPull::readDeviceBooks(0, *rows));
}

TEST_F(StatsPullTest, FetchedBookRowsLeaveTheLogAndCounterIdAlone) {
  writeLog();
  fullRefresh();
  const std::string log = fake::contents(LOG);
  const std::string upload = fake::contents(UploadState::PATH);
  ASSERT_FALSE(upload.empty());
  replyThroughDevices({"DEV00001"}, false);
  replyBookRows({"DEV00001"}, {DOC_A, docId(7)});
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows));
  EXPECT_STREQ(rows->books[1].title, "T");
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH), upload);  // holds counter_id
}

TEST_F(StatsPullTest, OtherAccountReadsAsNoCache) {
  writeLog();
  fullRefresh();
  syncCredentials.username = "someone-else";
  StatsPull::Info info;
  EXPECT_FALSE(StatsPull::loadInfo(info));
  EXPECT_EQ(StatsPull::state(), State::NEVER_SYNCED);
  syncCredentials.username = SyncCredentials{}.username;
  EXPECT_TRUE(StatsPull::loadInfo(info));
}

TEST_F(StatsPullTest, DamagedFileReadsAsNoCache) {
  writeLog();
  fullRefresh();
  const std::string good = fake::contents(StatsPull::PATH);
  StatsPull::Info info;

  // A flipped payload byte fails that section's checksum.
  std::string bytes = good;
  const size_t summaryPayload = StatsPull::HEADER_SIZE + SyncRequest::account().size() + StatsPull::RECORD_HEADER_SIZE;
  bytes[summaryPayload] ^= 1;
  fake::add(StatsPull::PATH, bytes);
  statsParsers::Summary summary;
  EXPECT_FALSE(StatsPull::loadSummary(summary));
  statsParsers::Overview overview;
  EXPECT_TRUE(StatsPull::loadOverview(overview));

  // A file cut short is invalid as a whole.
  fake::add(StatsPull::PATH, good.substr(0, good.size() - 1));
  EXPECT_FALSE(StatsPull::loadInfo(info));

  // A bool byte other than 0 or 1 is refused even with a matching checksum.
  bytes = good;
  const size_t hasHistory = summaryPayload + offsetof(statsParsers::Summary, hasHistory);
  bytes[hasHistory] = 2;
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < sizeof(statsParsers::Summary); i++) {
    hash = (hash ^ static_cast<uint8_t>(bytes[summaryPayload + i])) * 16777619u;
  }
  for (int i = 0; i < 4; i++) bytes[summaryPayload - 4 + i] = static_cast<char>(hash >> (8 * i));
  fake::add(StatsPull::PATH, bytes);
  EXPECT_TRUE(StatsPull::loadInfo(info));
  EXPECT_FALSE(StatsPull::loadSummary(summary));
}

TEST_F(StatsPullTest, BackupIsReadAfterACutOffReplace) {
  writeLog();
  fullRefresh();
  fake::add(StatsPull::BACKUP_PATH, fake::contents(StatsPull::PATH));
  fake::files.erase(StatsPull::PATH);
  StatsPull::Info info;
  EXPECT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
}

TEST_F(StatsPullTest, FailedWriteKeepsTheOldCache) {
  writeLog();
  fullRefresh();
  const std::string good = fake::contents(StatsPull::PATH);
  replyProbe();
  replySessions();
  replyGets();
  fake::failReplace = true;
  EXPECT_EQ(runRefresh(), State::FAILED);
  EXPECT_EQ(fake::contents(StatsPull::PATH), good);
  EXPECT_FALSE(Storage.exists(StatsPull::TEMP_PATH));
}

TEST_F(StatsPullTest, PerBookActivityIsBounded) {
  // More local books than MAX_BOOKS: only the most recent ones are asked for.
  const size_t books = StatsPull::MAX_BOOKS + 3;
  std::vector<std::string> docs;
  for (size_t i = 0; i < books; i++) {
    char doc[33];
    std::snprintf(doc, sizeof(doc), "%032zx", i + 1);
    docs.emplace_back(doc);
    append(doc, "Book", EPOCH + (DAY_1 + static_cast<int64_t>(i)) * DAY + 8 * 3600, 600);
  }
  replyProbe();
  replySessions();
  replyAcks();
  fakehttp::reply(200, fixture("get/summary.json"));
  fakehttp::reply(200, fixture("get/overview.json"));
  fakehttp::reply(200, fixture("get/activity.json"));
  fakehttp::reply(200, deviceBody("A1B2C3D4"));
  replyBookRows({"A1B2C3D4"});
  for (size_t i = 0; i < StatsPull::MAX_BOOKS; i++) fakehttp::reply(200, bookBody(docs[books - 1 - i]));
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 9u + StatsPull::MAX_BOOKS);
  EXPECT_EQ(r[7].url, deviceUrl("A1B2C3D4"));
  EXPECT_EQ(r[8].url, deviceBooksUrl("A1B2C3D4"));
  for (size_t i = 0; i < StatsPull::MAX_BOOKS; i++) {
    EXPECT_TRUE(startsWith(r[9 + i].url, bookUrl(docs[books - 1 - i]))) << r[9 + i].url;
  }
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.bookCount, StatsPull::MAX_BOOKS);
}

TEST_F(StatsPullTest, CacheHoldsTheOtherDevicesSnapshot) {
  writeLog();
  fullRefresh();
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
  EXPECT_EQ(info.deviceCount, 1u);
  EXPECT_EQ(info.devicesSkipped, 0u);
  statsParsers::DeviceStats device;
  uint32_t at = 0;
  ASSERT_TRUE(StatsPull::readDeviceStats(0, device, &at));
  EXPECT_STREQ(device.device.id, "A1B2C3D4");
  EXPECT_STREQ(device.device.name, "CrossInk");
  EXPECT_EQ(device.seconds, 184300u);
  EXPECT_EQ(device.lastDay, 9650);
  EXPECT_EQ(at, 1800000000u);
  EXPECT_FALSE(StatsPull::readDeviceStats(1, device, &at));
  EXPECT_EQ(at, 0u);
}

TEST_F(StatsPullTest, ThisDeviceIsNeverFetched) {
  writeLog();
  // The host's device id is A0A1A2A3A4A5; the server may spell it in either case.
  bool first = true;
  for (const char* self : {"A0A1A2A3A4A5", "a0a1a2a3a4a5"}) {
    fakehttp::reset();
    replyProbe();
    replySessions();
    if (first) replyAcks();  // the counters are sent once
    replyAccountGets(summaryBody({self, "BEEF0001"}));
    fakehttp::reply(200, deviceBody("BEEF0001"));
    replyBookRows({"BEEF0001"});
    replyBookActivities();
    EXPECT_EQ(runRefresh(), State::OK) << self;
    EXPECT_TRUE(fakehttp::responses.empty()) << self;
    const auto& r = fakehttp::requests;
    ASSERT_EQ(r.size(), first ? 11u : 9u) << self;
    EXPECT_EQ(r[r.size() - 4].url, deviceUrl("BEEF0001")) << self;
    EXPECT_EQ(r[r.size() - 3].url, deviceBooksUrl("BEEF0001")) << self;
    first = false;
    for (const auto& request : r) {
      EXPECT_EQ(request.url.find("device_id=A0A1A2A3A4A5"), std::string::npos) << self;
      EXPECT_EQ(request.url.find("device_id=a0a1a2a3a4a5"), std::string::npos) << self;
    }
    StatsPull::Info info;
    ASSERT_TRUE(StatsPull::loadInfo(info));
    EXPECT_EQ(info.deviceCount, 1u) << self;
    EXPECT_EQ(info.devicesSkipped, 0u) << self;
    statsParsers::DeviceStats device;
    ASSERT_TRUE(StatsPull::readDeviceStats(0, device)) << self;
    EXPECT_STREQ(device.device.id, "BEEF0001");
  }
}

TEST_F(StatsPullTest, SharedSessionIdIsNeverFetched) {
  writeLog();
  // The server may list the shared KOReader session id as a device, in either case.
  bool first = true;
  for (const char* shared : {"crosspoint-reader", "CrossPoint-Reader"}) {
    fakehttp::reset();
    replyProbe();
    replySessions();
    if (first) replyAcks();  // the counters are sent once
    replyAccountGets(summaryBody({shared, "BEEF0001"}));
    fakehttp::reply(200, deviceBody("BEEF0001"));
    replyBookRows({"BEEF0001"});
    replyBookActivities();
    EXPECT_EQ(runRefresh(), State::OK) << shared;
    EXPECT_TRUE(fakehttp::responses.empty()) << shared;
    const auto& r = fakehttp::requests;
    ASSERT_EQ(r.size(), first ? 11u : 9u) << shared;
    EXPECT_EQ(r[r.size() - 4].url, deviceUrl("BEEF0001")) << shared;
    EXPECT_EQ(r[r.size() - 3].url, deviceBooksUrl("BEEF0001")) << shared;
    first = false;
    for (const auto& request : r) {
      EXPECT_EQ(request.url.find("device_id=crosspoint-reader"), std::string::npos) << shared;
      EXPECT_EQ(request.url.find("device_id=CrossPoint-Reader"), std::string::npos) << shared;
    }
    StatsPull::Info info;
    ASSERT_TRUE(StatsPull::loadInfo(info));
    EXPECT_EQ(info.deviceCount, 1u) << shared;
    EXPECT_EQ(info.devicesSkipped, 0u) << shared;
    statsParsers::DeviceStats device;
    ASSERT_TRUE(StatsPull::readDeviceStats(0, device)) << shared;
    EXPECT_STREQ(device.device.id, "BEEF0001");
  }
}

TEST_F(StatsPullTest, DevicesBeyondTheSummaryListAreCountedNotFetched) {
  writeLog();
  std::vector<std::string> ids;
  for (int i = 0; i < 10; i++) ids.push_back("DEV0000" + std::to_string(i));
  replyProbe();
  replySessions();
  replyAcks();
  replyAccountGets(summaryBody(ids));
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) fakehttp::reply(200, deviceBody(ids[i]));
  replyBookRows(std::vector<std::string>(ids.begin(), ids.begin() + StatsPull::MAX_OTHER_DEVICES));
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 4u + 5u + 2 * StatsPull::MAX_OTHER_DEVICES);
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) {
    EXPECT_EQ(r[7 + i].url, deviceUrl(ids[i])) << i;
    EXPECT_EQ(r[7 + StatsPull::MAX_OTHER_DEVICES + i].url, deviceBooksUrl(ids[i])) << i;
  }
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
  EXPECT_EQ(info.deviceCount, StatsPull::MAX_OTHER_DEVICES);
  EXPECT_EQ(info.devicesSkipped, 2u);
  statsParsers::DeviceStats device;
  ASSERT_TRUE(StatsPull::readDeviceStats(7, device));
  EXPECT_STREQ(device.device.id, "DEV00007");
}

TEST_F(StatsPullTest, FailedDeviceGetKeepsItsOldRecordAndNotTheOthers) {
  const std::vector<std::string> ids = {"DEV00001", "DEV00002", "DEV00003"};
  for (const bool serverError : {true, false}) {
    SCOPED_TRACE(serverError ? "500" : "32 KiB body");
    fake::reset();
    fake::now = 1800000000;
    fakehttp::reset();
    writeLog();
    fullRefreshWithDevices(ids);

    fake::now += 3600;
    replyProbe();
    replySessions();
    replyAccountGets(summaryBody(ids));
    if (serverError) {
      fakehttp::reply(500, "");
    } else {
      fakehttp::reply(200, padded32KiB(deviceBody("DEV00001", "7")));
    }
    fakehttp::reply(200, deviceBody("DEV00002", "200000"));
    fakehttp::reply(200, deviceBody("DEV00003", "300000"));
    replyBookRows(ids);
    replyBookActivities();
    EXPECT_EQ(runRefresh(), State::OK);
    EXPECT_TRUE(fakehttp::responses.empty());
    ASSERT_EQ(fakehttp::requests.size(), 13u);
    EXPECT_EQ(fakehttp::requests[5].url, deviceUrl("DEV00001", "1792659600"));
    EXPECT_EQ(fakehttp::requests[6].url, deviceUrl("DEV00002", "1792659600"));
    EXPECT_EQ(fakehttp::requests[7].url, deviceUrl("DEV00003", "1792659600"));

    StatsPull::Info info;
    ASSERT_TRUE(StatsPull::loadInfo(info));
    EXPECT_EQ(info.state, State::OK);
    EXPECT_EQ(info.deviceCount, 3u);
    statsParsers::DeviceStats device;
    uint32_t at = 0;
    ASSERT_TRUE(loadDevice("DEV00001", device, &at));
    EXPECT_EQ(device.seconds, 184300u);
    EXPECT_EQ(at, 1800000000u);
    ASSERT_TRUE(loadDevice("DEV00002", device, &at));
    EXPECT_EQ(device.seconds, 200000u);
    EXPECT_EQ(at, 1800003600u);
    ASSERT_TRUE(loadDevice("DEV00003", device, &at));
    EXPECT_EQ(device.seconds, 300000u);
    EXPECT_EQ(at, 1800003600u);
  }
}

TEST_F(StatsPullTest, DeviceWithoutASnapshotIsDropped) {
  const std::vector<std::string> ids = {"DEV00001", "DEV00002", "DEV00003"};
  writeLog();
  fullRefreshWithDevices(ids);

  fake::now += 3600;
  replyProbe();
  replySessions();
  replyAccountGets(summaryBody(ids));
  fakehttp::reply(200, fixture("get/device_stats_empty.json"));  // the server has no snapshot of it
  fakehttp::reply(404, "");
  fakehttp::reply(200, deviceBody("DEV00003", "300000"));
  replyBookRows(ids);
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  EXPECT_EQ(fakehttp::requests.size(), 13u);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.state, State::OK);
  EXPECT_EQ(info.deviceCount, 1u);
  statsParsers::DeviceStats device;
  EXPECT_FALSE(loadDevice("DEV00001", device));
  EXPECT_FALSE(loadDevice("DEV00002", device));
  ASSERT_TRUE(loadDevice("DEV00003", device));
  EXPECT_EQ(device.seconds, 300000u);
}

TEST_F(StatsPullTest, FailedSummaryKeepsEveryDeviceAndTheSkippedCount) {
  std::vector<std::string> ids;
  for (int i = 0; i < 10; i++) ids.push_back("DEV0000" + std::to_string(i));
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  replyAccountGets(summaryBody(ids));
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) fakehttp::reply(200, deviceBody(ids[i]));
  replyBookRows(std::vector<std::string>(ids.begin(), ids.begin() + StatsPull::MAX_OTHER_DEVICES));
  ASSERT_EQ(runRefresh(), State::OK);
  fakehttp::reset();

  fake::now += 3600;
  replyProbe();
  replySessions();
  fakehttp::reply(503, "");  // summary
  fakehttp::reply(200, fixture("get/overview.json"));
  fakehttp::reply(200, fixture("get/activity.json"));
  fakehttp::reply(200, bookBody(DOC_B));
  fakehttp::reply(200, bookBody(DOC_A));
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  // No device GET: the summary did not say which devices to ask for.
  EXPECT_EQ(fakehttp::requests.size(), 7u);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceCount, StatsPull::MAX_OTHER_DEVICES);
  EXPECT_EQ(info.devicesSkipped, 2u);
  statsParsers::DeviceStats device;
  uint32_t at = 0;
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) {
    ASSERT_TRUE(StatsPull::readDeviceStats(i, device, &at)) << i;
    EXPECT_EQ(std::string(device.device.id), ids[i]);
    EXPECT_EQ(at, 1800000000u);
  }
}

TEST_F(StatsPullTest, DeviceTheSummaryNoLongerListsIsDropped) {
  writeLog();
  fullRefreshWithDevices({"DEV00001", "DEV00002", "DEV00003"});

  fake::now += 3600;
  replyProbe();
  replySessions();
  replyAccountGets(summaryBody({"DEV00001", "DEV00003"}));
  fakehttp::reply(200, deviceBody("DEV00001"));
  fakehttp::reply(200, deviceBody("DEV00003"));
  replyBookRows({"DEV00001", "DEV00003"});
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  EXPECT_EQ(fakehttp::requests.size(), 11u);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceCount, 2u);
  EXPECT_EQ(info.devicesSkipped, 0u);
  statsParsers::DeviceStats device;
  EXPECT_TRUE(loadDevice("DEV00001", device));
  EXPECT_FALSE(loadDevice("DEV00002", device));
  EXPECT_TRUE(loadDevice("DEV00003", device));
}

TEST_F(StatsPullTest, NoClockKeepsTheDevicesWithoutGets) {
  std::vector<std::string> ids;
  for (int i = 0; i < 10; i++) ids.push_back("DEV0000" + std::to_string(i));
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  replyAccountGets(summaryBody(ids));
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) fakehttp::reply(200, deviceBody(ids[i]));
  const std::vector<std::string> fetched(ids.begin(), ids.begin() + StatsPull::MAX_OTHER_DEVICES);
  replyBookRows(fetched);
  replyBookActivities();
  ASSERT_EQ(runRefresh(), State::OK);
  fakehttp::reset();

  // No clock: the refresh time is 0, so there is no since and no device snapshot GET. The book rows
  // need no clock and are still asked for.
  fake::now = 0;
  replyProbe();
  replySessions();
  replyAccountGets(summaryBody(ids));
  replyBookRows(fetched);
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  // Probe, sessions, the three account GETs and the two book GETs; the summary lists ten devices,
  // eight get book rows.
  ASSERT_EQ(fakehttp::requests.size(), 7u + StatsPull::MAX_OTHER_DEVICES);
  for (const auto& request : fakehttp::requests) {
    EXPECT_EQ(request.url.find("/api/v1/stats/global?device_id="), std::string::npos) << request.url;
  }
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) {
    EXPECT_EQ(fakehttp::requests[5 + i].url, deviceBooksUrl(ids[i])) << i;
  }

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceCount, StatsPull::MAX_OTHER_DEVICES);
  EXPECT_EQ(info.devicesSkipped, 2u);
  statsParsers::DeviceStats device;
  uint32_t at = 0;
  for (size_t i = 0; i < StatsPull::MAX_OTHER_DEVICES; i++) {
    ASSERT_TRUE(StatsPull::readDeviceStats(i, device, &at)) << i;
    EXPECT_EQ(std::string(device.device.id), ids[i]);
    EXPECT_EQ(at, 1800000000u);
  }
}

TEST_F(StatsPullTest, CacheHoldsTheOtherDevicesBookRows) {
  writeLog();
  replyThroughDevices({"A1B2C3D4"}, true);
  fakehttp::reply(200, deviceBooksBody("A1B2C3D4", {DOC_A, DOC_B}));
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 11u);
  EXPECT_EQ(r[8].url, deviceBooksUrl("A1B2C3D4"));
  // This device's id (A0A1A2A3A4A5) is never asked for.
  for (const auto& request : r) EXPECT_EQ(request.url.find("device_id=A0A1A2A3A4A5"), std::string::npos);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceBookCount, 1u);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  uint32_t at = 0;
  ASSERT_TRUE(StatsPull::readDeviceBooks(0, *rows, &at));
  EXPECT_EQ(at, 1800000000u);
  EXPECT_STREQ(rows->deviceId, "A1B2C3D4");
  EXPECT_FALSE(rows->cut);
  ASSERT_EQ(rows->count, 2u);
  EXPECT_STREQ(rows->books[0].document, DOC_A);
  EXPECT_STREQ(rows->books[1].document, DOC_B);
  EXPECT_EQ(rows->books[0].sessions, 2u);
  EXPECT_EQ(rows->books[0].seconds, 600u);
  EXPECT_EQ(rows->books[0].pages, 10u);
  EXPECT_FALSE(StatsPull::readDeviceBooks(1, *rows, &at));
  EXPECT_EQ(at, 0u);
}

TEST_F(StatsPullTest, BookRowsFollowTheNextCursor) {
  writeLog();
  replyThroughDevices({"DEV00001"}, true);
  fakehttp::reply(200, deviceBooksBody("DEV00001", {DOC_A}, "d1:ID"));
  fakehttp::reply(200, deviceBooksBody("DEV00001", {DOC_B}));
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 12u);
  EXPECT_EQ(r[8].url, deviceBooksUrl("DEV00001"));
  EXPECT_EQ(r[9].url, deviceBooksUrl("DEV00001", "d1%3AID"));
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows));
  EXPECT_FALSE(rows->cut);
  ASSERT_EQ(rows->count, 2u);
  EXPECT_STREQ(rows->books[0].document, DOC_A);
  EXPECT_STREQ(rows->books[1].document, DOC_B);
}

TEST_F(StatsPullTest, BookRowsPastThePageCapAreCachedAsCut) {
  writeLog();
  replyThroughDevices({"DEV00001"}, true);
  // Every page has a next cursor: the refresh stops asking at the cap.
  for (size_t page = 1; page <= StatsPull::MAX_DEVICE_BOOK_PAGES; page++) {
    fakehttp::reply(200, deviceBooksBody("DEV00001", {docId(page)}, "c" + std::to_string(page)));
  }
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  // One more page request would have taken a book activity reply.
  ASSERT_EQ(fakehttp::requests.size(), 10u + StatsPull::MAX_DEVICE_BOOK_PAGES);
  EXPECT_TRUE(fakehttp::responses.empty());
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows));
  EXPECT_TRUE(rows->cut);
  EXPECT_EQ(rows->count, StatsPull::MAX_DEVICE_BOOK_PAGES);
}

TEST_F(StatsPullTest, FailedBookRowsPageKeepsTheOldRecord) {
  writeLog();
  replyThroughDevices({"DEV00001"}, true);
  fakehttp::reply(200, deviceBooksBody("DEV00001", {DOC_A}, "n1"));
  fakehttp::reply(200, deviceBooksBody("DEV00001", {DOC_B}));
  ASSERT_EQ(runRefresh(), State::OK);
  fakehttp::reset();

  fake::now += 3600;
  replyThroughDevices({"DEV00001"}, false);
  fakehttp::reply(200, deviceBooksBody("DEV00001", {docId(9)}, "n1"));
  fakehttp::reply(500, "");
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  EXPECT_EQ(fakehttp::requests.size(), 10u);

  // Not the new first page alone: the whole old list stays.
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceBookCount, 1u);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  uint32_t at = 0;
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows, &at));
  EXPECT_EQ(at, 1800000000u);
  ASSERT_EQ(rows->count, 2u);
  EXPECT_STREQ(rows->books[0].document, DOC_A);
  EXPECT_STREQ(rows->books[1].document, DOC_B);
}

TEST_F(StatsPullTest, BookActivityFailuresNoLongerStopDeviceBookRows) {
  writeLog();
  replyProbe();
  replySessions();
  replyAcks();
  replyAccountGets(summaryBody({"DEV00001"}));
  fakehttp::reply(200, deviceBody("DEV00001"));
  replyBookRows({"DEV00001"}, {DOC_A});
  // The per-book GETs come last: two failures there stop nothing.
  fakehttp::reply(500, "");
  fakehttp::reply(500, "");
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  const auto& r = fakehttp::requests;
  ASSERT_EQ(r.size(), 11u);
  EXPECT_EQ(r[7].url, deviceUrl("DEV00001"));
  EXPECT_EQ(r[8].url, deviceBooksUrl("DEV00001"));
  EXPECT_TRUE(startsWith(r[9].url, bookUrl(DOC_B))) << r[9].url;
  EXPECT_TRUE(startsWith(r[10].url, bookUrl(DOC_A))) << r[10].url;

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.bookCount, 0u);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows));
  ASSERT_EQ(rows->count, 1u);
  EXPECT_STREQ(rows->books[0].document, DOC_A);
}

TEST_F(StatsPullTest, BookRowsNotFoundDropTheRecord) {
  const std::vector<std::string> ids = {"DEV00001", "DEV00002"};
  writeLog();
  fullRefreshWithDevices(ids, {DOC_A});

  fake::now += 3600;
  replyThroughDevices(ids, false);
  fakehttp::reply(404, "");
  fakehttp::reply(200, deviceBooksBody("DEV00002", {DOC_B}));
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceBookCount, 1u);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  EXPECT_FALSE(loadDeviceBooks("DEV00001", *rows));
  uint32_t at = 0;
  ASSERT_TRUE(loadDeviceBooks("DEV00002", *rows, &at));
  EXPECT_EQ(at, 1800003600u);
  ASSERT_EQ(rows->count, 1u);
  EXPECT_STREQ(rows->books[0].document, DOC_B);
}

TEST_F(StatsPullTest, DeviceTheSummaryNoLongerListsLosesItsBookRows) {
  writeLog();
  fullRefreshWithDevices({"DEV00001", "DEV00002"}, {DOC_A});

  fake::now += 3600;
  replyThroughDevices({"DEV00002"}, false);
  replyBookRows({"DEV00002"}, {DOC_B});
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceBookCount, 1u);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  EXPECT_FALSE(loadDeviceBooks("DEV00001", *rows));
  ASSERT_TRUE(loadDeviceBooks("DEV00002", *rows));
  EXPECT_STREQ(rows->books[0].document, DOC_B);
}

TEST_F(StatsPullTest, FailedSummaryKeepsEveryDeviceBooksRecord) {
  const std::vector<std::string> ids = {"DEV00001", "DEV00002", "DEV00003"};
  writeLog();
  fullRefreshWithDevices(ids, {DOC_A});

  fake::now += 3600;
  replyProbe();
  replySessions();
  fakehttp::reply(503, "");  // summary
  fakehttp::reply(200, fixture("get/overview.json"));
  fakehttp::reply(200, fixture("get/activity.json"));
  fakehttp::reply(200, bookBody(DOC_B));
  fakehttp::reply(200, bookBody(DOC_A));
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  // No device or book-row GET: the summary did not say which devices to ask for.
  EXPECT_EQ(fakehttp::requests.size(), 7u);

  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceBookCount, 3u);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  for (const auto& id : ids) {
    uint32_t at = 0;
    ASSERT_TRUE(loadDeviceBooks(id, *rows, &at)) << id;
    EXPECT_EQ(at, 1800000000u) << id;
    ASSERT_EQ(rows->count, 1u) << id;
    EXPECT_STREQ(rows->books[0].document, DOC_A) << id;
  }
}

TEST_F(StatsPullTest, NoClockStillFetchesBookRows) {
  writeLog();
  fullRefreshWithDevices({"DEV00001"}, {DOC_A});

  // No clock: no snapshot GET (it needs a since), but the book rows are replaced.
  fake::now = 0;
  replyThroughDevices({"DEV00001"}, false);
  fakehttp::responses.pop_back();  // the snapshot is not asked for
  replyBookRows({"DEV00001"}, {DOC_B});
  replyBookActivities();
  EXPECT_EQ(runRefresh(), State::OK);
  EXPECT_TRUE(fakehttp::responses.empty());
  ASSERT_EQ(fakehttp::requests.size(), 8u);
  EXPECT_EQ(fakehttp::requests[5].url, deviceBooksUrl("DEV00001"));

  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  uint32_t at = 1;
  ASSERT_TRUE(loadDeviceBooks("DEV00001", *rows, &at));
  EXPECT_EQ(at, 0u);
  ASSERT_EQ(rows->count, 1u);
  EXPECT_STREQ(rows->books[0].document, DOC_B);
}

}  // namespace
