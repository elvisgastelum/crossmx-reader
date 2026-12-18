#include <ArduinoJson.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <SecureHttpClient.h>
#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>

#include "KOReaderSyncClient.h"
#include "sync/SyncRequest.h"

#if CROSSMX_READING_STATS
#include "StatsDeviceId.h"
#include "StatsSyncClient.h"
#endif

namespace {
constexpr char MD5_OF_PASS[] = "1a1dc91c907325c69271ddf0c944bc72";
constexpr char URL[] = "https://sync.test/api/v1/stats/summary";

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

std::string header(const fakehttp::Request& request, const std::string& name) {
  for (const auto& [key, value] : request.headers) {
    if (key == name) return value;
  }
  return "<missing>";
}

class SyncTransport : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
  }
};

TEST_F(SyncTransport, SendKeepsUpstreamHeaders) {
  fakehttp::reply(200, "{}");
  SyncRequest sync;
  JsonDocument doc;
  ASSERT_TRUE(sync.send(URL, doc));
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  const auto& request = fakehttp::requests[0];
  EXPECT_EQ(request.method, "GET");
  EXPECT_EQ(header(request, "x-auth-user"), "reader");
  EXPECT_EQ(header(request, "x-auth-key"), MD5_OF_PASS);
  EXPECT_EQ(header(request, "Authorization"), "Basic cmVhZGVyOnBhc3M=");
  EXPECT_EQ(header(request, "Content-Type"), "application/json");
}

#if CROSSMX_READING_STATS
JsonDocument allowAll() {
  JsonDocument filter;
  filter.set(true);
  return filter;
}

int exchangeGet(SyncRequest& sync, JsonDocument& doc, const size_t maxBody = 1024, const uint8_t nesting = 4) {
  return sync.exchange(SyncRequest::Method::GET, URL, 0, doc, allowAll(), nesting, maxBody);
}

TEST_F(SyncTransport, ExchangeSendsTheSameHeadersAsSend) {
  syncCredentials.customHeaders = {{"X-Proxy", "1"}, {"", "skipped"}};
  for (const bool customAuthorization : {false, true}) {
    if (customAuthorization) syncCredentials.customHeaders.push_back({"authorization", "Bearer t"});
    fakehttp::reset();
    fakehttp::reply(200, "{}");
    fakehttp::reply(200, "{}");
    fakehttp::reply(200, "{}");
    SyncRequest sync;
    JsonDocument doc;
    ASSERT_TRUE(sync.send(URL, doc));
    ASSERT_EQ(exchangeGet(sync, doc), 200);
    ASSERT_EQ(sync.exchange(SyncRequest::Method::PUT, URL, 2, doc, allowAll(), 4, 1024), 200);
    ASSERT_EQ(fakehttp::requests.size(), 3u);
    EXPECT_EQ(fakehttp::requests[1].headers, fakehttp::requests[0].headers);
    EXPECT_EQ(fakehttp::requests[2].headers, fakehttp::requests[0].headers);
    EXPECT_EQ(header(fakehttp::requests[1], "x-auth-key"), MD5_OF_PASS);
    // A custom Authorization header, in any case, replaces Basic auth instead of adding a second one.
    EXPECT_EQ(header(fakehttp::requests[1], customAuthorization ? "authorization" : "Authorization"),
              customAuthorization ? "Bearer t" : "Basic cmVhZGVyOnBhc3M=");
    if (customAuthorization) EXPECT_EQ(header(fakehttp::requests[1], "Authorization"), "<missing>");
  }
}

TEST_F(SyncTransport, ExchangePutsTheBodyAndGetsNone) {
  fakehttp::reply(200, "{}");
  fakehttp::reply(200, "{}");
  SyncRequest sync;
  memcpy(sync.body(), "{\"a\":1}", 7);
  JsonDocument doc;
  ASSERT_EQ(sync.exchange(SyncRequest::Method::PUT, URL, 7, doc, allowAll(), 4, 1024), 200);
  ASSERT_EQ(sync.exchange(SyncRequest::Method::GET, URL, 7, doc, allowAll(), 4, 1024), 200);
  EXPECT_EQ(fakehttp::requests[0].method, "PUT");
  EXPECT_EQ(fakehttp::requests[0].body, "{\"a\":1}");
  EXPECT_EQ(fakehttp::requests[1].method, "GET");
  EXPECT_EQ(fakehttp::requests[1].body, "");
}

TEST_F(SyncTransport, ExchangeReturnsTheStatusAndParsesOnlyA200) {
  SyncRequest sync;
  JsonDocument doc;
  for (const int status : {401, 404, 500, 503, 403}) {
    fakehttp::reply(status, fixture("auth/unauthorized.json"));
    EXPECT_EQ(exchangeGet(sync, doc), status);
    EXPECT_TRUE(doc.isNull());
  }
  fakehttp::reply(200, "{\"seconds\":5,\"other\":1}");
  JsonDocument filter;
  filter["seconds"] = true;
  ASSERT_EQ(sync.exchange(SyncRequest::Method::GET, URL, 0, doc, filter, 4, 1024), 200);
  EXPECT_EQ(doc["seconds"].as<int>(), 5);
  EXPECT_FALSE(doc["other"].is<int>());
}

TEST_F(SyncTransport, ExchangeReturnsZeroWithoutAUsableAnswer) {
  SyncRequest sync;
  JsonDocument doc;
  EXPECT_EQ(exchangeGet(sync, doc), 0);  // no connection
  fakehttp::reply(-1);
  EXPECT_EQ(exchangeGet(sync, doc), 0);  // timeout
  fakehttp::reply(200, "{\"a\":1}", false);
  EXPECT_EQ(exchangeGet(sync, doc), 0);  // body cut short
  fakehttp::reply(503, "", false);
  EXPECT_EQ(exchangeGet(sync, doc), 0);
  fakehttp::reply(200, "{\"a\":");
  EXPECT_EQ(exchangeGet(sync, doc), 0);  // not JSON
  EXPECT_TRUE(doc.isNull());
  fakehttp::reply(200, "{\"a\":{\"b\":{\"c\":1}}}");
  EXPECT_EQ(exchangeGet(sync, doc, 1024, 2), 0);  // deeper than the caller's limit
  fakehttp::invalidUrl = URL;
  fakehttp::reply(200, "{}");
  EXPECT_EQ(exchangeGet(sync, doc), 0);
  fakehttp::invalidUrl.clear();
  EXPECT_EQ(sync.exchange(SyncRequest::Method::PUT, URL, SyncRequest::BUFFER_SIZE, doc, allowAll(), 4, 1024), 0);
  EXPECT_EQ(fakehttp::requests.size(), 6u);  // neither the bad URL nor the oversized PUT was sent
}

TEST_F(SyncTransport, ExchangeNeverParsesABodyOverTheCap) {
  const std::string padded = "{\"a\":\"" + std::string(90, 'x') + "\"}";  // 98 bytes
  SyncRequest sync;
  JsonDocument doc;
  fakehttp::reply(200, padded, true, 7);
  EXPECT_EQ(exchangeGet(sync, doc, padded.size()), 200);
  fakehttp::reply(200, padded, true, 7);
  EXPECT_EQ(exchangeGet(sync, doc, padded.size() - 1), 0);
  EXPECT_TRUE(doc.isNull());
  // A cap at or above the buffer is cut to BUFFER_SIZE - 1.
  const std::string full = "[" + std::string(SyncRequest::BUFFER_SIZE - 2, ' ') + "]";
  fakehttp::reply(200, full, true, 4096);
  EXPECT_EQ(exchangeGet(sync, doc, SyncRequest::BUFFER_SIZE * 2), 0);
  fakehttp::reply(200, full.substr(0, full.size() - 2) + "]", true, 4096);
  EXPECT_EQ(exchangeGet(sync, doc, SyncRequest::BUFFER_SIZE * 2), 200);
  // An over-long 200 stops at the cap instead of downloading the rest.
  fakehttp::chunksDelivered = 0;
  fakehttp::reply(200, std::string(SyncRequest::BUFFER_SIZE * 4, 'x'), true, 1000);
  EXPECT_EQ(exchangeGet(sync, doc), 0);
  EXPECT_EQ(fakehttp::chunksDelivered, 2u);
  // An over-long error page is drained and still reports its status.
  fakehttp::reply(404, std::string(SyncRequest::BUFFER_SIZE * 2, 'x'), true, 4096);
  EXPECT_EQ(exchangeGet(sync, doc), 404);
}

// --- StatsSyncClient status mapping ---

using Client = StatsSyncClient;
using Endpoint = StatsSyncClient::Endpoint;
using Outcome = StatsSyncClient::Outcome;
using Mode = StatsSyncClient::Mode;

Outcome putGlobal(SyncRequest& sync, const Mode mode, JsonDocument& response) {
  Client client(sync, true, mode);
  memcpy(sync.body(), "{}", 2);
  return client.put(Endpoint::COUNTERS_GLOBAL, "/api/v1/stats/counters/global", 2, response);
}

TEST_F(SyncTransport, OfferedUsesTheUpstreamGate) {
  SyncRequest sync;
  fakehttp::reply(200, fixture("auth/probe_offered.json"));
  EXPECT_TRUE(Client::offered(sync, "abc"));
  EXPECT_EQ(fakehttp::requests.back().url, "https://sync.test/api/v1/bookmarks/abc?cursor=0&limit=1");
  fakehttp::reply(200, "{\"sync_version\":1}");
  EXPECT_FALSE(Client::offered(sync, "abc"));
  fakehttp::reply(404);
  EXPECT_FALSE(Client::offered(sync, "abc"));
  syncCredentials.serverType = KOReaderServerType::OTHER;
  fakehttp::reply(200, fixture("auth/probe_offered.json"));
  EXPECT_TRUE(Client::offered(sync, "abc"));
  const size_t sent = fakehttp::requests.size();
  syncCredentials.serverType = KOReaderServerType::KOSYNC;
  EXPECT_FALSE(Client::offered(sync, "abc"));
  syncCredentials.serverType = KOReaderServerType::CROSSPOINT;
  syncCredentials.credentials = false;
  EXPECT_FALSE(Client::offered(sync, "abc"));
  EXPECT_EQ(fakehttp::requests.size(), sent);
}

TEST_F(SyncTransport, NotOfferedSendsNothing) {
  SyncRequest sync;
  Client client(sync, false, Mode::REFRESH);
  JsonDocument doc;
  EXPECT_EQ(client.put(Endpoint::COUNTERS_GLOBAL, "/x", 2, doc), Outcome::NOT_OFFERED);
  EXPECT_EQ(client.get(Endpoint::SUMMARY, "/x", doc, allowAll(), 4, 1024), Outcome::NOT_OFFERED);
  EXPECT_TRUE(fakehttp::requests.empty());
}

TEST_F(SyncTransport, AcknowledgedPutIsOk) {
  SyncRequest sync;
  JsonDocument response;
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::OK);
  EXPECT_EQ(response["until"].as<long long>(), 1752345678);
  EXPECT_EQ(fakehttp::requests[0].url, "https://sync.test/api/v1/stats/counters/global");
  EXPECT_EQ(fakehttp::requests[0].method, "PUT");
}

TEST_F(SyncTransport, SignInFailureIsNotRemembered) {
  SyncRequest sync;
  JsonDocument response;
  fakehttp::reply(401, fixture("auth/unauthorized.json"));
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::SIGN_IN_FAILED);
  EXPECT_FALSE(HalStorage::getInstance().exists(Client::Unsupported::PATH));
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::OK);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
}

TEST_F(SyncTransport, TransientFailuresMarkNothing) {
  SyncRequest sync;
  JsonDocument response;
  fakehttp::reply(-1);
  fakehttp::reply(500);
  fakehttp::reply(503, "busy");
  fakehttp::reply(200, fixture("auth/legacy_ack.json"));  // 200 without the counter_ids ack
  fakehttp::reply(200, "{\"counter_ids\":0}");
  fakehttp::reply(200, fixture("auth/counters_ack.json"), false);
  for (int i = 0; i < 7; ++i) EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::TRANSIENT) << i;
  EXPECT_EQ(fakehttp::requests.size(), 7u);  // the last one had no connection
  EXPECT_FALSE(HalStorage::getInstance().exists(Client::Unsupported::PATH));
}

TEST_F(SyncTransport, NotFoundMarksTheEndpointAndSleepSkipsIt) {
  SyncRequest sync;
  JsonDocument response;
  fakehttp::reply(404);
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::UNSUPPORTED);
  const std::string file = fake::contents(Client::Unsupported::PATH);
  ASSERT_GE(file.size(), 4u);
  EXPECT_EQ(static_cast<uint8_t>(file[0]), Client::Unsupported::VERSION);

  // Skipped quietly on later sleep syncs, with no request.
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::UNSUPPORTED);
  EXPECT_EQ(fakehttp::requests.size(), 1u);

  // Other endpoints are still sent.
  Client client(sync, true, Mode::SLEEP);
  fakehttp::reply(200, "{}");
  JsonDocument doc;
  EXPECT_EQ(client.get(Endpoint::SUMMARY, "/api/v1/stats/summary", doc, allowAll(), 4, 1024), Outcome::OK);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
}

TEST_F(SyncTransport, MarksBelongToOneAccount) {
  SyncRequest sync;
  JsonDocument response;
  fakehttp::reply(404);
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::UNSUPPORTED);
  syncCredentials.username = "other";
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::OK);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
}

TEST_F(SyncTransport, UnknownMarkFileVersionReadsAsNoMarks) {
  fake::add(Client::Unsupported::PATH, std::string("\x02\x01\x00\x00", 4));
  EXPECT_EQ(Client::Unsupported::load(), 0);
  fake::add(Client::Unsupported::PATH, std::string("\x01\x01\x00", 3));
  EXPECT_EQ(Client::Unsupported::load(), 0);
}

TEST_F(SyncTransport, TornMarkFileReadsAsNoMarks) {
  const std::string account = SyncRequest::account();
  const std::string header = std::string("\x01\x01", 2) + static_cast<char>(account.size()) + '\0';
  fake::add(Client::Unsupported::PATH, header + account);
  ASSERT_EQ(Client::Unsupported::load(), 1);  // the intact file, for contrast
  fake::add(Client::Unsupported::PATH, header);
  EXPECT_EQ(Client::Unsupported::load(), 0);
  fake::add(Client::Unsupported::PATH, header + account.substr(0, account.size() / 2));
  EXPECT_EQ(Client::Unsupported::load(), 0);
  fake::add(Client::Unsupported::PATH, header + account + "x");
  EXPECT_EQ(Client::Unsupported::load(), 0);
}

TEST_F(SyncTransport, UnknownBookIsNotAnUnsupportedEndpoint) {
  SyncRequest sync;
  JsonDocument doc;
  for (int i = 0; i < 2; ++i) {
    Client client(sync, true, Mode::SLEEP);
    fakehttp::reply(404);
    EXPECT_EQ(client.get(Endpoint::BOOK_ACTIVITY, "/api/v1/stats/books/abc/activity?tz=0", doc, allowAll(), 4, 1024),
              Outcome::NOT_FOUND);
  }
  EXPECT_EQ(fakehttp::requests.size(), 2u);  // the second book is still asked
  EXPECT_FALSE(HalStorage::getInstance().exists(Client::Unsupported::PATH));
}

TEST_F(SyncTransport, RefreshRetriesAndClearsTheMark) {
  SyncRequest sync;
  JsonDocument response;
  fakehttp::reply(404);
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::UNSUPPORTED);
  // Refresh retries; a second 404 keeps the mark.
  fakehttp::reply(404);
  EXPECT_EQ(putGlobal(sync, Mode::REFRESH, response), Outcome::UNSUPPORTED);
  EXPECT_EQ(fakehttp::requests.size(), 2u);
  EXPECT_NE(Client::Unsupported::load(), 0);
  // A transient failure on retry keeps it too.
  fakehttp::reply(503);
  EXPECT_EQ(putGlobal(sync, Mode::REFRESH, response), Outcome::TRANSIENT);
  EXPECT_NE(Client::Unsupported::load(), 0);
  // A success clears it, and sleep sync sends again.
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(putGlobal(sync, Mode::REFRESH, response), Outcome::OK);
  EXPECT_EQ(Client::Unsupported::load(), 0);
  EXPECT_FALSE(HalStorage::getInstance().exists(Client::Unsupported::PATH));
  fakehttp::reply(200, fixture("auth/counters_ack.json"));
  EXPECT_EQ(putGlobal(sync, Mode::SLEEP, response), Outcome::OK);
  EXPECT_EQ(fakehttp::requests.size(), 5u);
}

TEST_F(SyncTransport, StatsDeviceIdComesFromTheMac) {
  EXPECT_EQ(statsDeviceId::get(), "A0A1A2A3A4A5");  // harness MAC a0:a1:a2:a3:a4:a5
  EXPECT_EQ(statsDeviceId::get().size(), statsDeviceId::LENGTH);
  EXPECT_STREQ(KOReaderSyncClient::DEVICE_ID, "crosspoint-reader");  // session uploads unchanged
}
#endif
}  // namespace
