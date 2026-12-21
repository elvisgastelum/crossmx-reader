#include <ArduinoJson.h>
#include <HalMemory.h>
#include <KOReaderCredentialStore.h>
#include <SecureHttpClient.h>
#include <SyncDeadline.h>
#include <gtest/gtest.h>

#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "KOReaderSyncClient.h"
#include "sync/SyncRequest.h"

namespace {
using Error = KOReaderSyncClient::Error;
constexpr char URL[] = "https://sync.test/api/v1/x";
constexpr uint32_t TOTAL = 20000;
constexpr uint32_t WRAP_START = UINT32_MAX - 1000;

class SyncDeadlineTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
  }
};

#if CROSSMX_READING_STATS
JsonDocument allowAll() {
  JsonDocument filter;
  filter.set(true);
  return filter;
}
#endif

// One way to send a request. run() returns the raw result; ok and failed are its two values.
struct Path {
  const char* name;
  std::function<int()> run;
  int ok, failed;
  std::string body;  // a good answer
};

std::vector<Path> paths() {
  const std::string progress = R"({"progress":"p","percentage":0.5,"timestamp":7})";
  std::vector<Path> list;
  list.push_back({"send GET",
                  [] {
                    SyncRequest sync;
                    JsonDocument doc;
                    return static_cast<int>(sync.send(URL, doc));
                  },
                  1, 0, "{}"});
  list.push_back({"send upload",
                  [] {
                    SyncRequest sync;
                    JsonDocument doc;
                    doc["a"] = 1;
                    return static_cast<int>(sync.send(URL, doc, true));
                  },
                  1, 0, "{}"});
  list.push_back({"sendBody",
                  [] {
                    SyncRequest sync;
                    memcpy(sync.body(), "{}", 2);
                    JsonDocument doc;
                    return static_cast<int>(sync.sendBody(URL, 2, doc));
                  },
                  1, 0, "{}"});
#if CROSSMX_READING_STATS
  list.push_back({"exchange",
                  [] {
                    SyncRequest sync;
                    JsonDocument doc;
                    return sync.exchange(SyncRequest::Method::GET, URL, 0, doc, allowAll(), 4, 1024);
                  },
                  200, 0, "{}"});
#endif
  list.push_back({"getProgress",
                  [] {
                    KOReaderProgress out;
                    return static_cast<int>(KOReaderSyncClient::getProgress("doc", out));
                  },
                  Error::OK, Error::NETWORK_ERROR, progress});
  list.push_back({"updateProgress",
                  [] {
                    KOReaderProgress in;
                    in.document = "doc";
                    in.progress = "p";
                    in.percentage = 0.5f;
                    return static_cast<int>(KOReaderSyncClient::updateProgress(in));
                  },
                  Error::OK, Error::NETWORK_ERROR, "{}"});
  return list;
}

void answer(const std::string& body, const uint32_t headerDelayMs = 0) {
  fakehttp::reply(200, body);
  fakehttp::responses.back().headerDelayMs = headerDelayMs;
}

// A 200 whose body trickles in one byte per second for 10 s.
void trickle() {
  fakehttp::reply(200, "0123456789", true, 1);
  fakehttp::responses.back().chunkDelayMs = 1000;
}

TEST_F(SyncDeadlineTest, WithoutDeadlineNothingIsSetAndSlowAnswersSucceed) {
  for (const auto& path : paths()) {
    SCOPED_TRACE(path.name);
    for (const uint32_t delay : {0u, 14000u}) {
      fakehttp::reset();
      answer(path.body, delay);
      EXPECT_EQ(path.run(), path.ok);
      ASSERT_EQ(fakehttp::requests.size(), 1u);
      EXPECT_EQ(fakehttp::requests[0].timeoutMs, 0u);
      EXPECT_FALSE(fakehttp::requests[0].abortable);
    }
  }
}

TEST_F(SyncDeadlineTest, EachRequestGetsFiveSecondsOrWhatIsLeft) {
  for (const uint32_t start : {0u, WRAP_START}) {
    for (const auto& path : paths()) {
      SCOPED_TRACE(path.name);
      for (const auto& [elapsed, expected] : {std::pair<uint32_t, uint32_t>{0, 5000}, {18000, 2000}}) {
        fakehttp::reset();
        fakehttp::nowMs = start;
        SyncDeadline deadline(fakehttp::clock, TOTAL);
        fakehttp::nowMs += elapsed;
        answer(path.body);
        EXPECT_EQ(path.run(), path.ok);
        ASSERT_EQ(fakehttp::requests.size(), 1u);
        EXPECT_EQ(fakehttp::requests[0].timeoutMs, expected);
        EXPECT_TRUE(fakehttp::requests[0].abortable);
      }
    }
  }
}

TEST_F(SyncDeadlineTest, SlowHeaderFailsAfterExactlyTheLimit) {
  for (const uint32_t start : {0u, WRAP_START}) {
    for (const auto& path : paths()) {
      SCOPED_TRACE(path.name);
      fakehttp::reset();
      fakehttp::nowMs = start;
      SyncDeadline deadline(fakehttp::clock, TOTAL);
      answer(path.body, 20000);
      EXPECT_EQ(path.run(), path.failed);
      EXPECT_EQ(static_cast<uint32_t>(fakehttp::nowMs - start), 5000u);
    }
  }
}

TEST_F(SyncDeadlineTest, SpentLimitSendsNothing) {
  for (const uint32_t start : {0u, WRAP_START}) {
    for (const auto& path : paths()) {
      SCOPED_TRACE(path.name);
      fakehttp::reset();
      fakehttp::nowMs = start;
      SyncDeadline deadline(fakehttp::clock, TOTAL);
      fakehttp::nowMs += TOTAL;
      answer(path.body);
      EXPECT_EQ(path.run(), path.failed);
      EXPECT_TRUE(fakehttp::requests.empty());
    }
  }
}

TEST_F(SyncDeadlineTest, AnswerStillArrivingAtTheLimitFailsAsNetworkError) {
  SyncDeadline deadline(fakehttp::clock, TOTAL);
  SyncRequest sync;
  JsonDocument doc;
  trickle();
  EXPECT_FALSE(sync.send(URL, doc));
  EXPECT_EQ(fakehttp::nowMs, 5000u);
#if CROSSMX_READING_STATS
  fakehttp::nowMs = 0;
  trickle();
  EXPECT_EQ(sync.exchange(SyncRequest::Method::GET, URL, 0, doc, allowAll(), 4, 1024), 0);
  EXPECT_EQ(fakehttp::nowMs, 5000u);
#endif
  fakehttp::nowMs = 0;
  trickle();
  KOReaderProgress out;
  EXPECT_EQ(KOReaderSyncClient::getProgress("doc", out), Error::NETWORK_ERROR);
  EXPECT_EQ(fakehttp::nowMs, 5000u);
}

TEST_F(SyncDeadlineTest, UpdateProgressStaysOkWhenOnlyTheBodyIsCut) {
  SyncDeadline deadline(fakehttp::clock, TOTAL);
  trickle();
  KOReaderProgress in;
  in.document = "doc";
  EXPECT_EQ(KOReaderSyncClient::updateProgress(in), Error::OK);
}

TEST_F(SyncDeadlineTest, RequestsShareTheTotal) {
  SyncDeadline deadline(fakehttp::clock, TOTAL);
  SyncRequest sync;
  JsonDocument doc;
  for (int i = 0; i < 5; ++i) answer("{}", 60000);
  for (int i = 0; i < 5; ++i) EXPECT_FALSE(sync.send(URL, doc));
  EXPECT_EQ(fakehttp::requests.size(), 4u);
  EXPECT_EQ(fakehttp::nowMs, TOTAL);
}

TEST_F(SyncDeadlineTest, DeadlinesEndAndNest) {
  SyncRequest sync;
  JsonDocument doc;
  auto timeoutOfNextRequest = [&] {
    answer("{}");
    EXPECT_TRUE(sync.send(URL, doc));
    return fakehttp::requests.back().timeoutMs;
  };
  {
    SyncDeadline outer(fakehttp::clock, TOTAL);
    {
      SyncDeadline inner(fakehttp::clock, 3000);
      EXPECT_EQ(timeoutOfNextRequest(), 3000u);
    }
    EXPECT_EQ(timeoutOfNextRequest(), 5000u);
  }
  // A new client has no timeout set; the old one would keep its last value.
  SyncRequest fresh;
  answer("{}");
  EXPECT_TRUE(fresh.send(URL, doc));
  EXPECT_EQ(fakehttp::requests.back().timeoutMs, 0u);
  EXPECT_FALSE(fakehttp::requests.back().abortable);
}

TEST_F(SyncDeadlineTest, AccountSetupIgnoresTheDeadline) {
  for (const bool spent : {false, true}) {
    fakehttp::reset();
    SyncDeadline deadline(fakehttp::clock, TOTAL);
    if (spent) fakehttp::nowMs += TOTAL;
    answer("");
    answer("");
    EXPECT_EQ(KOReaderSyncClient::authenticate(), Error::OK);
    EXPECT_EQ(KOReaderSyncClient::createUser(), Error::OK);
    ASSERT_EQ(fakehttp::requests.size(), 2u);
    for (const auto& request : fakehttp::requests) {
      EXPECT_EQ(request.timeoutMs, 0u);
      EXPECT_FALSE(request.abortable);
    }
  }
}

TEST_F(SyncDeadlineTest, GetProgressKeepsItsStatusMapping) {
  const std::string good = R"({"progress":"p","percentage":0.25,"device":"d","device_id":"id","timestamp":99,)"
                           R"("position":{"pctQ":250000,"spine":3,"page":4,"pages":9,"para":2,"xpath":"x"}})";
  struct Case {
    int status;
    std::string body;
    Error expected;
  };
  for (const auto& c : {Case{200, good, Error::OK}, Case{204, "", Error::NOT_FOUND}, Case{404, "", Error::NOT_FOUND},
                        Case{401, "", Error::AUTH_FAILED}, Case{500, "", Error::SERVER_ERROR},
                        Case{200, "{broken", Error::JSON_ERROR}, Case{-1, "", Error::NETWORK_ERROR}}) {
    SCOPED_TRACE(c.status);
    fakehttp::reset();
    fakehttp::reply(c.status, c.body);
    KOReaderProgress out;
    EXPECT_EQ(KOReaderSyncClient::getProgress("doc", out), c.expected);
    EXPECT_EQ(fakehttp::requests[0].method, "GET");
    EXPECT_EQ(fakehttp::requests[0].url, "https://sync.test/syncs/progress/doc?position_kinds=locator,percentage");
    EXPECT_EQ(fakehttp::requests[0].body, "");
  }
  fakehttp::reset();
  fakehttp::reply(200, good, true, 7);  // arrives in pieces
  KOReaderProgress out;
  ASSERT_EQ(KOReaderSyncClient::getProgress("doc", out), Error::OK);
  EXPECT_EQ(out.document, "doc");
  EXPECT_EQ(out.progress, "p");
  EXPECT_FLOAT_EQ(out.percentage, 0.25f);
  EXPECT_EQ(out.device, "d");
  EXPECT_EQ(out.deviceId, "id");
  EXPECT_EQ(out.timestamp, 99);
  ASSERT_TRUE(out.position.has_value());
  EXPECT_EQ(out.position->pctQ, 250000u);
  EXPECT_EQ(out.position->spineIndex, 3);
  EXPECT_EQ(out.position->pageNumber, 4);
  EXPECT_EQ(out.position->totalPages, 9);
  EXPECT_EQ(out.position->paragraphIndex, 2);
  EXPECT_EQ(out.position->xpath, "x");
}

TEST_F(SyncDeadlineTest, UpdateProgressKeepsItsRequestAndStatusMapping) {
  KOReaderProgress in;
  in.document = "doc";
  in.progress = "p";
  in.percentage = 0.5f;
  in.position = KOReaderRichPosition{};
  in.position->pctQ = 500000;
  fakehttp::reply(200, "{}");
  ASSERT_EQ(KOReaderSyncClient::updateProgress(in), Error::OK);
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  const auto& request = fakehttp::requests[0];
  EXPECT_EQ(request.method, "PUT");
  EXPECT_EQ(request.url, "https://sync.test/syncs/progress");
  bool json = false, user = false;
  for (const auto& [name, value] : request.headers) {
    json |= name == "Content-Type" && value == "application/json";
    user |= name == "x-auth-user" && value == "reader";
  }
  EXPECT_TRUE(json);
  EXPECT_TRUE(user);
  JsonDocument sent;
  ASSERT_FALSE(deserializeJson(sent, request.body));
  EXPECT_STREQ(sent["document"], "doc");
  EXPECT_STREQ(sent["progress"], "p");
  EXPECT_FLOAT_EQ(sent["percentage"].as<float>(), 0.5f);
  EXPECT_STREQ(sent["device"], "CrossPoint");
  EXPECT_STREQ(sent["device_id"], "crosspoint-reader");
  EXPECT_EQ(sent["position"]["pctQ"].as<uint32_t>(), 500000u);

  for (const auto& [status, expected] : {std::pair<int, Error>{201, Error::OK},
                                         {204, Error::OK},
                                         {401, Error::AUTH_FAILED},
                                         {500, Error::SERVER_ERROR},
                                         {-1, Error::NETWORK_ERROR}}) {
    SCOPED_TRACE(status);
    fakehttp::reply(status);
    EXPECT_EQ(KOReaderSyncClient::updateProgress(in), expected);
  }
}
}  // namespace
