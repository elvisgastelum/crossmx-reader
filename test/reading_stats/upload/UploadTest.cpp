#include <ArduinoJson.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Preferences.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "PageSidecar.h"
#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsMath.h"
#include "StatsSyncClient.h"
#include "StatsUploader.h"
#include "UploadState.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"
#include "sync/SyncRequest.h"

namespace {

using Outcome = StatsSyncClient::Outcome;

constexpr int64_t DAY = 86400;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t DAY_1 = 9800;       // 2026-10-31, a Saturday
constexpr int32_t DAY_2 = 9801;       // 2026-11-01, a Sunday
constexpr char COUNTER_ID[] = "0102030405060708090a0b0c0d0e0f10";
constexpr char GLOBAL_URL[] = "https://sync.test/api/v1/stats/counters/global";
constexpr char BOOKS_URL[] = "https://sync.test/api/v1/stats/counters/books";
const char* const DOC_A = "0123456789abcdef0123456789abcdef";
const char* const DOC_B = "fedcba9876543210fedcba9876543210";
const std::string LOG = SessionLogReader::LOG_PATH;

int64_t at(const int32_t day, const int hour) { return EPOCH + int64_t{day} * DAY + hour * 3600; }

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

struct Line {
  std::string doc = DOC_A;
  std::string title = "Book A";
  int64_t start = 0;
  uint32_t secs = 600;
  int from = 0;
  int to = 100;
};

// The upstream writer's line, path included (src/sync/ReadingSessionLog.cpp).
void append(const Line& l) {
  std::string title;
  for (const char c : l.title) {
    if (static_cast<unsigned char>(c) < 0x20) {
      char escaped[8];
      std::snprintf(escaped, sizeof(escaped), "\\u%04x", c);
      title += escaped;
      continue;
    }
    if (c == '"' || c == '\\') title += '\\';
    title += c;
  }
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + l.doc + "\",\"start\":" + std::to_string(l.start) +
                     ",\"secs\":" + std::to_string(l.secs) + ",\"tz\":0,\"from\":" + std::to_string(l.from) +
                     ",\"to\":" + std::to_string(l.to) + ",\"title\":\"" + title + "\",\"path\":\"/books/private/" +
                     l.doc + ".epub\"}\n");
}

// An X4: no clock chip, sessions dated by SNTP, one session stamped before any clock was set.
void writeX4Log() {
  append({DOC_A, "Book A", at(DAY_1, 8), 600, 0, 5000});
  PageSidecar::append(at(DAY_1, 8), 30);
  append({DOC_B, "Book \"B\"", 1000, 60, 0, 10});
  append({DOC_A, "Book A", at(DAY_2, 13), 1200, 5000, 10000});
  PageSidecar::append(at(DAY_2, 13), 50);
  append({DOC_B, "Book \"B\"", at(DAY_2, 20), 300, 10, 100});
}

std::string docId(const int n) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032x", n + 1);
  return doc;
}

JsonDocument parse(const std::string& text) {
  JsonDocument doc;
  EXPECT_FALSE(deserializeJson(doc, text)) << text;
  return doc;
}

std::string text(JsonVariantConst value) {
  std::string out;
  serializeJson(value, out);
  return out;
}

// Every key of expected is in actual with the same value, and actual has no other key.
void expectSameObject(JsonObjectConst expected, JsonObjectConst actual, const std::string& where) {
  EXPECT_EQ(expected.size(), actual.size()) << where << ": " << text(actual);
  for (const JsonPairConst field : expected) {
    const std::string key = field.key().c_str();
    ASSERT_TRUE(actual[key].is<JsonVariantConst>() && !actual[key].isNull()) << where << " lacks " << key;
    EXPECT_EQ(text(field.value()), text(actual[key])) << where << "." << key;
  }
}

void ackAll(const int times = 2) {
  for (int i = 0; i < times; i++) fakehttp::reply(200, fixture("auth/counters_ack.json"));
}

Outcome runUpload(const StatsSyncClient::Mode mode = StatsSyncClient::Mode::SLEEP) {
  SyncRequest sync;
  StatsSyncClient client(sync, true, mode);
  return StatsUploader::upload(sync, client);
}

size_t requestsTo(const std::string& url) {
  size_t n = 0;
  for (const auto& r : fakehttp::requests) n += r.url == url;
  return n;
}

std::string storedCounterId() {
  const std::string state = fake::contents(UploadState::PATH);
  if (state.size() < UploadState::HEADER_SIZE) return {};
  std::string hex;
  for (size_t i = 4; i < 20; i++) {
    char byte[3];
    std::snprintf(byte, sizeof(byte), "%02x", static_cast<uint8_t>(state[i]));
    hex += byte;
  }
  return hex;
}

UploadState::LastUpload lastResult() { return UploadState::lastUpload(SyncRequest::account()); }

// The upload as the sync at sleep calls it: marked endpoints are skipped.
void uploadAtSleep() {
  SyncRequest sync;
  StatsSyncClient client(sync, true, StatsSyncClient::Mode::SLEEP);
  StatsUploader::upload(sync, client);
}

class StatsUpload : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::chipNow = 0;
    fake::now = 1800000000;
    fake::rawTime = 500;  // Estimated, but time() reads no date, so today is NO_DAY
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
    fake::nextRandom = 0;
    fake::failReplace = false;
  }
};

TEST_F(StatsUpload, X4GlobalSnapshotMatchesFixture) {
  writeX4Log();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  const auto& request = fakehttp::requests[0];
  EXPECT_EQ(request.method, "PUT");
  EXPECT_EQ(request.url, GLOBAL_URL);
  const JsonDocument expected = parse(fixture("put/counters_global_x4.json"));
  const JsonDocument actual = parse(request.body);
  expectSameObject(expected.as<JsonObjectConst>(), actual.as<JsonObjectConst>(), "global");
  // No clock chip, yet the SNTP-dated sessions fill the buckets, the bitmap and the streak.
  EXPECT_EQ(actual["tod"][0], 600);
  EXPECT_EQ(actual["dow"][6], 1500);
  EXPECT_EQ(actual["anchor_day"], DAY_2);
  EXPECT_EQ(actual["streak"], 2);
  EXPECT_NE(std::string(actual["history_b64"] | ""), std::string(124, 'A'));
}

// The day the global snapshot is anchored to, or -1 when no request was made.
int globalAnchorDay() {
  for (const auto& request : fakehttp::requests) {
    if (request.url == GLOBAL_URL) return parse(request.body)["anchor_day"] | -1;
  }
  return -1;
}

TEST_F(StatsUpload, EstimatedTodayIsSent) {
  writeX4Log();
  ackAll();
  fake::rawTime = at(DAY_2 + 5, 9);  // floor known, no SNTP, no chip: Estimated
  ASSERT_EQ(timeState::now().state, timeState::State::Estimated);
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(globalAnchorDay(), DAY_2 + 5);
}

TEST_F(StatsUpload, TrustedTodayIsSentAsBefore) {
  writeX4Log();
  ackAll();
  fake::chipNow = at(DAY_2 + 3, 9);  // a clock chip with a plausible date
  fake::rawTime = at(DAY_2 + 1, 9);  // time() behind it: the chip's day is sent, as before
  ASSERT_EQ(timeState::now().state, timeState::State::Trusted);
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(globalAnchorDay(), DAY_2 + 3);
}

TEST_F(StatsUpload, CheckedManualRecordWithTheChipNotYetWrittenSendsTheNetworkDay) {
  writeX4Log();
  ackAll();
  fake::chipNow = at(DAY_2 + 1, 9);  // the chip reads a wrong day
  fake::now = at(DAY_2 + 1, 9);
  fake::rawTime = at(DAY_2 + 1, 9);
  uint32_t generation = 0;
  ASSERT_EQ(manualClock::store(at(DAY_2 + 5, 9) - 30, generation), manualClock::Set::SET);
  fake::now = at(DAY_2 + 5, 9);
  fake::rawTime = at(DAY_2 + 5, 9);
  timeSource::recordStep(at(DAY_2 + 1, 9), at(DAY_2 + 5, 9));  // network time, not yet written to the chip
  manualClock::Due due{};
  ASSERT_TRUE(manualClock::checkDue(due));
  manualClock::finishCheck(due);
  ASSERT_TRUE(manualClock::chipWriteDue());
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(globalAnchorDay(), DAY_2 + 5);
}

TEST_F(StatsUpload, SleepUploadSendsAnEstimatedToday) {
  writeX4Log();
  ackAll();
  fake::rawTime = at(DAY_2 + 5, 9);
  uploadAtSleep();
  EXPECT_EQ(globalAnchorDay(), DAY_2 + 5);
}

TEST_F(StatsUpload, NeverSyncedTodayFallsBackToTheNewestSessionDay) {
  writeX4Log();
  ackAll();
  fake::now = 0;  // no floor, no SNTP, no chip
  ASSERT_EQ(timeState::now().state, timeState::State::NeverSynced);
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(globalAnchorDay(), DAY_2);
}

TEST_F(StatsUpload, X4BooksMatchFixture) {
  writeX4Log();
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  fakehttp::reply(200, fixture("put/books_ack.json"));
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  const auto& request = fakehttp::requests[1];
  EXPECT_EQ(request.method, "PUT");
  EXPECT_EQ(request.url, BOOKS_URL);
  const JsonDocument expected = parse(fixture("put/counters_books_x4.json"));
  const JsonDocument actual = parse(request.body);
  EXPECT_EQ(text(expected["device_id"]), text(actual["device_id"]));
  EXPECT_EQ(text(expected["device"]), text(actual["device"]));
  EXPECT_EQ(actual.as<JsonObjectConst>().size(), 3u);
  ASSERT_EQ(actual["items"].size(), expected["items"].size());
  for (size_t i = 0; i < expected["items"].size(); i++) {
    expectSameObject(expected["items"][i], actual["items"][i], "item " + std::to_string(i));
  }
}

TEST_F(StatsUpload, BodiesNeverCarryFilePaths) {
  writeX4Log();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  for (const auto& r : fakehttp::requests) {
    EXPECT_EQ(r.body.find("/books/"), std::string::npos) << r.body;
    EXPECT_EQ(r.body.find("path"), std::string::npos) << r.body;
  }
}

TEST_F(StatsUpload, NothingChangedSendsNoRequest) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  fakehttp::reset();
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_TRUE(fakehttp::requests.empty());
}

TEST_F(StatsUpload, EmptyLogSendsNothingAndMakesNoCounterId) {
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_FALSE(Storage.exists(UploadState::PATH));
}

TEST_F(StatsUpload, NewSessionResendsGlobalAndOnlyItsBook) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  fakehttp::reset();
  append({DOC_B, "Book \"B\"", at(DAY_2 + 1, 9), 400, 100, 200});
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(parse(fakehttp::requests[0].body)["sessions"], 5);
  const JsonDocument books = parse(fakehttp::requests[1].body);
  ASSERT_EQ(books["items"].size(), 1u);
  EXPECT_EQ(books["items"][0]["document"], DOC_B);
  EXPECT_EQ(books["items"][0]["seconds"], 760);
}

TEST_F(StatsUpload, CounterIdIsMadeOnceAndKept) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(storedCounterId(), COUNTER_ID);
  for (int day = 2; day < 5; day++) {
    append({DOC_A, "Book A", at(DAY_2 + day, 9), 100, 10000, 10000});
    ackAll();
    ASSERT_EQ(runUpload(), Outcome::OK);
  }
  EXPECT_EQ(storedCounterId(), COUNTER_ID);
  EXPECT_EQ(fake::nextRandom, UploadState::COUNTER_ID_BYTES);
  for (const auto& r : fakehttp::requests) EXPECT_TRUE(r.url == GLOBAL_URL || r.url == BOOKS_URL) << r.url;
}

TEST_F(StatsUpload, AnotherAccountResendsEverythingWithTheSameCounterId) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  fakehttp::reset();
  syncCredentials.username = "other";
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(parse(fakehttp::requests[0].body)["counter_id"], COUNTER_ID);
  EXPECT_EQ(parse(fakehttp::requests[1].body)["items"].size(), 2u);
  EXPECT_EQ(storedCounterId(), COUNTER_ID);
}

TEST_F(StatsUpload, NotFoundMarksUnsupportedAndNeverFallsBackToLegacyUrls) {
  writeX4Log();
  fakehttp::reply(404);
  fakehttp::reply(404);
  EXPECT_EQ(runUpload(), Outcome::UNSUPPORTED);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(fakehttp::requests[0].url, GLOBAL_URL);
  EXPECT_EQ(fakehttp::requests[1].url, BOOKS_URL);
  const uint8_t marks = StatsSyncClient::Unsupported::load();
  EXPECT_TRUE(marks & (1u << static_cast<uint8_t>(StatsSyncClient::Endpoint::COUNTERS_GLOBAL)));
  EXPECT_TRUE(marks & (1u << static_cast<uint8_t>(StatsSyncClient::Endpoint::COUNTERS_BOOKS)));

  // Sleep sync skips both quietly; nothing was acknowledged, so the Refresh mode sends both again.
  fakehttp::reset();
  EXPECT_EQ(runUpload(), Outcome::UNSUPPORTED);
  EXPECT_TRUE(fakehttp::requests.empty());
  ackAll();
  EXPECT_EQ(runUpload(StatsSyncClient::Mode::REFRESH), Outcome::OK);
  EXPECT_EQ(requestsTo(GLOBAL_URL), 1u);
  EXPECT_EQ(requestsTo(BOOKS_URL), 1u);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
}

TEST_F(StatsUpload, GlobalNotFoundStillSendsBooks) {
  writeX4Log();
  fakehttp::reply(404);
  ackAll(1);
  EXPECT_EQ(runUpload(), Outcome::UNSUPPORTED);
  EXPECT_EQ(requestsTo(BOOKS_URL), 1u);
  fakehttp::reset();
  EXPECT_EQ(runUpload(), Outcome::UNSUPPORTED);
  EXPECT_TRUE(fakehttp::requests.empty());
}

TEST_F(StatsUpload, SignInFailureIsNotAcknowledgedAndStops) {
  writeX4Log();
  fakehttp::reply(401, fixture("auth/unauthorized.json"));
  EXPECT_EQ(runUpload(), Outcome::SIGN_IN_FAILED);
  EXPECT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(StatsSyncClient::Unsupported::load(), 0);
  fakehttp::reset();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
}

TEST_F(StatsUpload, TimeoutIsTransientAndRetried) {
  writeX4Log();
  ackAll(1);
  // No second answer: the books PUT fails like a dropped connection.
  EXPECT_EQ(runUpload(), Outcome::TRANSIENT);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(StatsSyncClient::Unsupported::load(), 0);
  fakehttp::reset();
  ackAll(1);
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(fakehttp::requests[0].url, BOOKS_URL);
}

TEST_F(StatsUpload, AnswerWithoutCounterIdsIsNotAcknowledged) {
  writeX4Log();
  fakehttp::reply(200, fixture("auth/legacy_ack.json"));
  EXPECT_EQ(runUpload(), Outcome::TRANSIENT);
  fakehttp::reset();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(requestsTo(GLOBAL_URL), 1u);
}

TEST_F(StatsUpload, StateTooShortForTheCounterIdSendsNothingAndKeepsTheFile) {
  writeX4Log();
  const std::string cut = std::string(1, static_cast<char>(UploadState::VERSION)) + std::string(9, '\x07');
  fake::add(UploadState::PATH, cut);
  EXPECT_EQ(runUpload(), Outcome::TRANSIENT);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_EQ(fake::contents(UploadState::PATH), cut);
}

TEST_F(StatsUpload, AnotherVersionKeepsTheCounterIdAndResends) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  std::string state = fake::contents(UploadState::PATH);
  state[0] = static_cast<char>(UploadState::VERSION + 1);
  fake::add(UploadState::PATH, state);
  fakehttp::reset();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(parse(fakehttp::requests[0].body)["counter_id"], COUNTER_ID);
  EXPECT_EQ(fake::contents(UploadState::PATH)[0], UploadState::VERSION);
  EXPECT_EQ(storedCounterId(), COUNTER_ID);
}

TEST_F(StatsUpload, CutOffReplaceIsReadFromTheBackup) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  // Power lost inside Storage.replaceFile: the old file is already .bak, the new one not yet in place.
  fake::add(UploadState::BACKUP_PATH, fake::contents(UploadState::PATH));
  Storage.remove(UploadState::PATH);
  fakehttp::reset();
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_TRUE(fakehttp::requests.empty());
  append({DOC_B, "Book \"B\"", at(DAY_2 + 1, 9), 400, 100, 200});
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(parse(fakehttp::requests[0].body)["counter_id"], COUNTER_ID);
  EXPECT_EQ(parse(fakehttp::requests[1].body)["items"].size(), 1u);
  EXPECT_EQ(fake::nextRandom, UploadState::COUNTER_ID_BYTES);
}

TEST_F(StatsUpload, SleepUploadSkipsMarkedEndpointsWithoutWork) {
  writeX4Log();
  ASSERT_TRUE(
      StatsSyncClient::Unsupported::save((1u << static_cast<uint8_t>(StatsSyncClient::Endpoint::COUNTERS_GLOBAL)) |
                                         (1u << static_cast<uint8_t>(StatsSyncClient::Endpoint::COUNTERS_BOOKS))));
  uploadAtSleep();
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_FALSE(Storage.exists(StatsCache::PATH));
  EXPECT_FALSE(Storage.exists(UploadState::PATH));
}

TEST_F(StatsUpload, SleepUploadSendsBothSnapshots) {
  writeX4Log();
  ackAll();
  uploadAtSleep();
  EXPECT_EQ(requestsTo(GLOBAL_URL), 1u);
  EXPECT_EQ(requestsTo(BOOKS_URL), 1u);
}

TEST_F(StatsUpload, ResultIsUploadedWithTheClockTimeAfterAFullUpload) {
  writeX4Log();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(lastResult().result, UploadState::Result::UPLOADED);
  EXPECT_EQ(lastResult().at, static_cast<uint32_t>(fake::now));
}

TEST_F(StatsUpload, ResultIsFailedAfterATransientFailure) {
  writeX4Log();
  ackAll(1);
  EXPECT_EQ(runUpload(), Outcome::TRANSIENT);
  EXPECT_EQ(lastResult().result, UploadState::Result::FAILED);
}

TEST_F(StatsUpload, ResultIsFailedAfterASignInFailure) {
  writeX4Log();
  fakehttp::reply(401, fixture("auth/unauthorized.json"));
  EXPECT_EQ(runUpload(), Outcome::SIGN_IN_FAILED);
  EXPECT_EQ(lastResult().result, UploadState::Result::FAILED);
}

TEST_F(StatsUpload, ResultIsUploadedWhenOneEndpointIsUnsupported) {
  writeX4Log();
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  fakehttp::reply(404);
  EXPECT_EQ(runUpload(), Outcome::UNSUPPORTED);
  EXPECT_EQ(lastResult().result, UploadState::Result::UPLOADED);
}

TEST_F(StatsUpload, ResultIsKeptWhenNoEndpointIsTried) {
  writeX4Log();
  ASSERT_TRUE(UploadState::recordResult(UploadState::Result::FAILED, 1234, SyncRequest::account()));
  ASSERT_TRUE(
      StatsSyncClient::Unsupported::save((1u << static_cast<uint8_t>(StatsSyncClient::Endpoint::COUNTERS_GLOBAL)) |
                                         (1u << static_cast<uint8_t>(StatsSyncClient::Endpoint::COUNTERS_BOOKS))));
  uploadAtSleep();
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_EQ(lastResult().result, UploadState::Result::FAILED);
  EXPECT_EQ(lastResult().at, 1234u);
}

TEST_F(StatsUpload, ResultIsKeptWhenBothEndpointsAnswerNotFound) {
  writeX4Log();
  ASSERT_TRUE(UploadState::recordResult(UploadState::Result::FAILED, 1234, SyncRequest::account()));
  fakehttp::reply(404);
  fakehttp::reply(404);
  EXPECT_EQ(runUpload(), Outcome::UNSUPPORTED);
  EXPECT_EQ(lastResult().result, UploadState::Result::FAILED);
  EXPECT_EQ(lastResult().at, 1234u);
}

TEST_F(StatsUpload, SleepUploadRecordsUploaded) {
  writeX4Log();
  ackAll();
  uploadAtSleep();
  EXPECT_EQ(lastResult().result, UploadState::Result::UPLOADED);
}

TEST_F(StatsUpload, ResultOfAnotherAccountReadsAsNone) {
  writeX4Log();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  EXPECT_EQ(UploadState::lastUpload(SyncRequest::account() + "-other").result, UploadState::Result::NONE);
}

TEST_F(StatsUpload, DamagedRecordsKeepTheCounterIdAndResend) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  // A cut file: the header stays readable, the records do not.
  std::string state = fake::contents(UploadState::PATH);
  state.resize(state.size() - 3);
  fake::add(UploadState::PATH, state);
  fakehttp::reset();
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_EQ(parse(fakehttp::requests[0].body)["counter_id"], COUNTER_ID);
}

TEST_F(StatsUpload, CounterIdThatCannotBeStoredIsNeverSent) {
  writeX4Log();
  ASSERT_NE(StatsCache::update(), StatsCache::UpdateResult::FAILED);
  fake::failReplace = true;
  EXPECT_EQ(runUpload(), Outcome::TRANSIENT);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_FALSE(Storage.exists(UploadState::PATH));
}

TEST_F(StatsUpload, StateFileLayout) {
  writeX4Log();
  ackAll();
  ASSERT_EQ(runUpload(), Outcome::OK);
  const std::string state = fake::contents(UploadState::PATH);
  const std::string account = SyncRequest::account();
  ASSERT_EQ(state.size(), UploadState::HEADER_SIZE + account.size() + 2 * UploadState::RECORD_SIZE);
  EXPECT_EQ(state[0], UploadState::VERSION);
  EXPECT_EQ(state[24], 2);  // book records
  EXPECT_EQ(static_cast<size_t>(state[28]), account.size());
  EXPECT_EQ(state.substr(UploadState::HEADER_SIZE, account.size()), account);
  EXPECT_NE(state.substr(20, 4), std::string(4, '\0'));                                     // global acknowledged
  EXPECT_EQ(static_cast<uint8_t>(state[UploadState::HEADER_SIZE + account.size()]), 0x01);  // DOC_A
}

TEST_F(StatsUpload, ManyBooksGoInBatchesOfTwentyAcrossSyncs) {
  for (int n = 0; n < 70; n++) append({docId(n), "Book " + std::to_string(n), at(DAY_1, 10), 60, 0, 50});
  for (int i = 0; i < 4; i++) fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u + StatsUploader::MAX_BOOK_BATCHES);
  size_t sent = 0;
  for (size_t i = 1; i < fakehttp::requests.size(); i++) {
    const JsonDocument books = parse(fakehttp::requests[i].body);
    EXPECT_LE(books["items"].size(), StatsUploader::MAX_BATCH);
    EXPECT_EQ(books["items"][0]["document"], docId(static_cast<int>(sent)));
    sent += books["items"].size();
  }
  EXPECT_EQ(sent, 60u);
  fakehttp::reset();
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  const JsonDocument rest = parse(fakehttp::requests[0].body);
  ASSERT_EQ(rest["items"].size(), 10u);
  EXPECT_EQ(rest["items"][0]["document"], docId(60));
}

TEST_F(StatsUpload, DailyKeepsTheNewestTwentyDays) {
  for (int d = 0; d < 25; d++) append({DOC_A, "Book A", at(DAY_1 + d, 10), 100u + d, 0, 50});
  append({DOC_A, "Book A", at(DAY_1 + 24, 18), 7, 50, 60});
  ackAll();
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_EQ(fakehttp::requests.size(), 2u);
  const JsonDocument books = parse(fakehttp::requests[1].body);
  JsonArrayConst daily = books["items"][0]["daily"];
  ASSERT_EQ(daily.size(), StatsUploader::MAX_DAILY);
  EXPECT_EQ(daily[0]["date"], "2026-11-05");  // DAY_1 + 5
  EXPECT_EQ(daily[0]["seconds"], 105);
  EXPECT_EQ(daily[19]["date"], "2026-11-24");
  EXPECT_EQ(daily[19]["seconds"], 124 + 7);
  for (JsonVariantConst day : daily) EXPECT_EQ(day["counter_id"], COUNTER_ID);
}

TEST_F(StatsUpload, LongTitlesFillTheBufferAndTheRestFollowsInTheNextBatch) {
  // Quotes take two bytes each once escaped: twenty such items with full daily lists exceed the
  // 32 KB buffer.
  const std::string title(80, '"');
  for (int n = 0; n < 20; n++) {
    for (int d = 0; d < 20; d++) append({docId(n), title, at(DAY_1 + d, 10), 60, 0, 50});
  }
  for (int i = 0; i < 3; i++) fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(runUpload(), Outcome::OK);
  ASSERT_GE(fakehttp::requests.size(), 3u);
  size_t sent = 0;
  for (size_t i = 1; i < fakehttp::requests.size(); i++) {
    EXPECT_LT(fakehttp::requests[i].body.size(), SyncRequest::BUFFER_SIZE);
    const JsonDocument books = parse(fakehttp::requests[i].body);
    EXPECT_EQ(books["items"][0]["document"], docId(static_cast<int>(sent)));
    EXPECT_EQ(std::string(books["items"][0]["title"] | ""), title);
    sent += books["items"].size();
  }
  EXPECT_EQ(sent, 20u);
}

}  // namespace
