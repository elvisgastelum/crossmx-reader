// The book step of the sync at sleep, as it behaves today: which requests syncEngine::syncOnSleep sends, in which
// order, and what it answers. The extensions, the document id and the progress mapper are fakes.
#include <ArduinoJson.h>
#include <Epub.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <KOReaderDocumentId.h>
#include <ProgressMapper.h>
#include <SecureHttpClient.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "SessionLogReader.h"
#include "clippings/ClippingSync.h"
#include "sync/BookmarkSync.h"
#include "sync/SyncEngine.h"
#include "sync/SyncRequest.h"
#include "sync/WakeSync.h"

namespace {
const std::string DOC = "0123456789abcdef0123456789abcdef";
const std::string BOOK = "/books/a.epub";
const std::string BASE = "https://sync.test";
int keepCalls = 0;
float keptPercentage = 0;
bool keepWorks = true;
}  // namespace

// Link-level fakes. Each has the signature of the real function.
std::string KOReaderDocumentId::calculate(const std::string&) { return DOC; }
std::string KOReaderDocumentId::calculateFromFilename(const std::string&) { return DOC; }
SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition&) {
  return {"/body/DocFragment[1]/body/p[1]", 0.5f};
}
bool wakeSync::keepForOpen(syncEngine::Pull& pull) {
  keepCalls++;
  keptPercentage = pull.remote.percentage;
  return keepWorks;
}
bool clippingSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/clippings", doc);
}
bool bookmarkSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/bookmarks", doc);
}

namespace {

using Trace = std::vector<std::string>;

const std::string CLIPPINGS = "GET /fake/clippings";
const std::string PROBE = "GET /api/v1/bookmarks/" + DOC;
const std::string BOOKMARKS = "GET /fake/bookmarks";
const std::string SESSIONS = "PUT /api/v1/stats/sessions";
const std::string GET = "GET /syncs/progress/" + DOC;
const std::string PUT = "PUT /syncs/progress";

struct Server {
  int clippings = 200;
  int get = 200;
  int put = 200;
  float percentage = 0.25f;  // of the server's record; the local page is at 0.5
} server;

std::string pathOf(const std::string& url) {
  const std::string path = url.substr(BASE.size());
  return path.substr(0, path.find('?'));
}

void answer(const fakehttp::Request& request) {
  const std::string path = pathOf(request.url);
  fakehttp::Response response{200, "{}"};
  if (path == "/fake/clippings") response.status = server.clippings;
  if (path.rfind("/api/v1/bookmarks/", 0) == 0) response.body = R"({"sync_version":2})";
  if (path == "/api/v1/stats/sessions") response.body = R"({"accepted_session_ids":[]})";
  if (path == "/syncs/progress") response.status = server.put;
  if (path.rfind("/syncs/progress/", 0) == 0) {
    response.status = server.get;
    response.body = R"({"progress":"x","percentage":)" + std::to_string(server.percentage) +
                    R"(,"device":"d","device_id":"i","timestamp":5})";
  }
  fakehttp::responses.push_back(response);
}

Trace trace() {
  Trace out;
  for (const auto& request : fakehttp::requests) out.push_back(request.method + " " + pathOf(request.url));
  return out;
}

bool syncBook() {
  syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
  EXPECT_TRUE(syncEngine::prepareSleepSync());
  return syncEngine::syncOnSleep();
}

class SleepBookStepTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake_epub::reset();
    fake_heap::freeBytes = 200000;
    fake_heap::largestBlockBytes = 100000;
    fakehttp::reset();
    fakehttp::onRequest = answer;
    server = Server{};
    keepCalls = 0;
    keepWorks = true;
    syncCredentials = SyncCredentials{};
    syncCredentials.syncClippings = true;
    fake::add(SessionLogReader::LOG_PATH, "{\"doc\":\"" + DOC +
                                              "\",\"start\":1760000000,\"secs\":60,\"tz\":0,\"from\":0,\"to\":10,"
                                              "\"title\":\"Book\"}\n");
  }
  void TearDown() override { fakehttp::reset(); }
};

TEST_F(SleepBookStepTest, TheExtensionsGoFirstThenTheLocalPositionAndNoStatisticsCounters) {
  EXPECT_TRUE(syncBook());

  EXPECT_EQ(trace(), (Trace{CLIPPINGS, PROBE, BOOKMARKS, SESSIONS, GET, PUT}));
  JsonDocument put;
  ASSERT_FALSE(deserializeJson(put, fakehttp::requests.back().body));
  EXPECT_EQ(put["document"].as<std::string>(), DOC);
  EXPECT_EQ(put["percentage"].as<float>(), 0.5f);
  EXPECT_FALSE(syncEngine::sleepSyncPending()) << "the noted book is used up";
  EXPECT_FALSE(syncEngine::syncOnSleep());
  EXPECT_EQ(fakehttp::requests.size(), 6u);
}

TEST_F(SleepBookStepTest, WhatTheServerAnswersDecidesTheUploadAndTheResult) {
  struct Case {
    const char* name;
    Server server;
    Trace progress;  // after the extensions
    bool result;
  };
  const Case cases[] = {{"further on the server", {200, 200, 200, 0.75f}, {GET}, true},
                        {"no record", {200, 404, 200}, {GET, PUT}, true},
                        {"clippings fail", {500}, {}, false},
                        {"GET fails", {200, 500}, {GET}, false},
                        {"PUT fails", {200, 200, 500}, {GET, PUT}, false}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    server = c.server;

    EXPECT_EQ(syncBook(), c.result);

    Trace expected{CLIPPINGS, PROBE, BOOKMARKS, SESSIONS};
    expected.insert(expected.end(), c.progress.begin(), c.progress.end());
    EXPECT_EQ(trace(), expected);
    EXPECT_FALSE(syncEngine::sleepSyncPending());
    EXPECT_EQ(keepCalls, c.server.percentage > 0.5f ? 1 : 0) << "only a further position waits for the book";
  }
}

TEST_F(SleepBookStepTest, AFurtherPositionThatCannotBeKeptIsAFailure) {
  server.percentage = 0.75f;
  keepWorks = false;
  EXPECT_FALSE(syncBook()) << "so the next wake asks the server again";
  EXPECT_EQ(keepCalls, 1);
  EXPECT_EQ(keptPercentage, 0.75f);
}

}  // namespace
