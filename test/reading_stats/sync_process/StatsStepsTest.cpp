// The statistics steps inside the real SyncProcess, against a scripted server. The join, the dating and the network
// time are fakes: Wi-Fi is up from the start.
//
// Heap: the steps add no new kind of block. Each makes one SyncRequest, as the refresh and the sleep sync do. Up then
// uses the blocks of readingSessionLog::upload and StatsUploader, down those of StatsPull, where the book rows of one
// reader stay the reference: DeviceBooks, 5,924 bytes for 32 rows.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Preferences.h>
#include <SecureHttpClient.h>
#include <SyncDeadline.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "PageSidecar.h"
#include "SessionLogReader.h"
#include "StatsCache.h"
#include "StatsPull.h"
#include "StatsSteps.h"
#include "StatsUploader.h"
#include "SyncProcess.h"
#include "UploadState.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/ClockSyncRun.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"

namespace wifiJoin {
int joins = 0;
Result join(const Options&) {
  joins++;
  return Result::FAILED;
}
}  // namespace wifiJoin
namespace clockSyncRun {
void radioOff() {}
}  // namespace clockSyncRun
namespace dating {
Result dateAndPublish(size_t, uint16_t) { return {}; }
}  // namespace dating
namespace heldSessions {
size_t held = 0;
size_t count() { return held; }
}  // namespace heldSessions
namespace networkTime {
bool needed() { return false; }
Wait waitForNewStep(uint32_t, StopFn, void*) { return Wait::TIMED_OUT; }
}  // namespace networkTime
namespace stepLog {
bool save() { return true; }
}  // namespace stepLog

namespace {

using State = StatsPull::State;
using syncProcess::Outcome;
using syncProcess::Skip;
using syncProcess::Status;
using syncProcess::StepId;
using syncProcess::Trigger;
using Urls = std::vector<std::string>;

static_assert(sizeof(statsParsers::DeviceBooks) == 5924);

constexpr Trigger ALL_TRIGGERS[] = {Trigger::SLEEP, Trigger::WAKE_SPLASH, Trigger::SILENT_WAKE, Trigger::MANUAL};
constexpr int64_t DAY = 86400;
constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t DAY_1 = 9800;       // 2026-10-31
constexpr int32_t DAY_2 = 9801;       // 2026-11-01
const std::string DOC_A = "0123456789abcdef0123456789abcdef";
const std::string DOC_B = "fedcba9876543210fedcba9876543210";
const std::string LOG = SessionLogReader::LOG_PATH;
const std::string API = "https://sync.test/api/v1/";
const std::string PROBE = "bookmarks/" + DOC_B + "?cursor=0&limit=1";

int64_t at(const int32_t day, const int hour) { return EPOCH + int64_t{day} * DAY + hour * 3600; }

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  EXPECT_FALSE(text.str().empty()) << name;
  return text.str();
}

void append(const std::string& doc, const std::string& title, const int64_t start, const uint32_t secs, const int from,
            const int to) {
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + doc + "\",\"start\":" + std::to_string(start) +
                     ",\"secs\":" + std::to_string(secs) + ",\"tz\":0,\"from\":" + std::to_string(from) + ",\"to\":" +
                     std::to_string(to) + ",\"title\":\"" + title + "\",\"path\":\"/books/" + doc + ".epub\"}\n");
}

// The log behind fixtures/put/counters_*_x4.json, as in ../upload/UploadTest.cpp. Book B is the newest line.
void writeX4Log() {
  append(DOC_A, "Book A", at(DAY_1, 8), 600, 0, 5000);
  PageSidecar::append(at(DAY_1, 8), 30);
  append(DOC_B, "Book \\\"B\\\"", 1000, 60, 0, 10);
  append(DOC_A, "Book A", at(DAY_2, 13), 1200, 5000, 10000);
  PageSidecar::append(at(DAY_2, 13), 50);
  append(DOC_B, "Book \\\"B\\\"", at(DAY_2, 20), 300, 10, 100);
}

std::string counterId() { return fake::contents(UploadState::PATH).substr(4, 16); }

bool startsWith(const std::string& text, const std::string& prefix) { return text.rfind(prefix, 0) == 0; }

// The path of a request after /api/v1/, without the query of the statistics GETs.
std::string shortUrl(const fakehttp::Request& request) {
  std::string url = request.url;
  if (startsWith(url, API)) url = url.substr(API.size());
  if (startsWith(url, "stats/")) url = url.substr(0, url.find('?'));
  return request.method + " " + url;
}

Urls urls() {
  Urls all;
  for (const auto& request : fakehttp::requests) all.push_back(shortUrl(request));
  return all;
}

std::string bodyOf(const std::string& url) {
  for (const auto& request : fakehttp::requests) {
    if (shortUrl(request) == url) return request.body;
  }
  return {};
}

void expectJson(const std::string& actual, const std::string& expected) {
  JsonDocument a;
  JsonDocument b;
  ASSERT_FALSE(deserializeJson(a, actual)) << actual;
  ASSERT_FALSE(deserializeJson(b, expected));
  EXPECT_TRUE(a == b) << actual;
}

// A CrossPoint Sync server that has everything. It accepts the sessions it is sent.
fakehttp::Response crossPointSync(const fakehttp::Request& request) {
  const std::string url = shortUrl(request);
  if (startsWith(url, "GET bookmarks/")) return {200, fixture("auth/probe_offered.json")};
  if (url == "PUT stats/sessions") {
    JsonDocument sent;
    deserializeJson(sent, request.body);
    JsonDocument answer;
    for (JsonVariantConst item : sent["items"].as<JsonArrayConst>()) {
      answer["accepted_session_ids"].add(item["session_id"]);
    }
    std::string body;
    serializeJson(answer, body);
    return {200, body};
  }
  if (startsWith(url, "PUT stats/counters/")) return {200, fixture("auth/counters_ack.json")};
  if (url == "GET stats/summary") return {200, fixture("get/summary.json")};
  if (url == "GET stats/overview") return {200, fixture("get/overview.json")};
  if (url == "GET stats/activity") return {200, fixture("get/activity.json")};
  if (url == "GET stats/global") return {200, fixture("get/device_stats.json")};
  if (url == "GET stats/books") return {200, fixture("get/device_books_last_page.json")};
  return {404, ""};  // the activity of a book the server does not know
}

fakehttp::Response stockKosync(const fakehttp::Request&) { return {404, fixture("auth/kosync_not_found.html")}; }

// Offers the extensions, but has no /stats route.
fakehttp::Response withoutStats(const fakehttp::Request& request) {
  return startsWith(shortUrl(request), "GET bookmarks/") ? crossPointSync(request) : stockKosync(request);
}

const Urls UPLOADS{"GET " + PROBE, "PUT stats/sessions", "PUT stats/counters/global", "PUT stats/counters/books"};
const Urls DOWNLOADS{"GET stats/summary",
                     "GET stats/overview",
                     "GET stats/activity",
                     "GET stats/global",
                     "GET stats/books",
                     "GET stats/books/" + DOC_B + "/activity",
                     "GET stats/books/" + DOC_A + "/activity"};

Urls joined(Urls a, const Urls& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

class StatsStepsTest : public ::testing::Test {
 protected:
  bool stop = false;
  bool bookNeedsWifi = true;
  void (*onDated)(void*, const dating::Result&) = nullptr;
  void (*onStep)(void*, StepId, const syncProcess::Report&) = nullptr;

  void SetUp() override {
    fake::reset();
    fake::chipNow = 0;
    fake::now = 1800000000;
    fake::rawTime = 500;  // time() holds no date, so today is unknown, as in the fixtures
    fake::nextRandom = 0;
    fake::failReplace = false;
    fake_nvs::clearKeyed();
    manualClock::detail::reset();
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    syncCredentials = SyncCredentials{};
    wifiJoin::joins = 0;
    heldSessions::held = 0;
    fake_wifi::reset();
    fake_wifi::joining = true;
    fake_wifi::joiningSsid = "A";
    fake_wifi::joinAfter["A"] = 0;
    fake_arduino::ticks = 100000;
    fakehttp::reset();
    fakehttp::onTick = [] { ++fake_arduino::ticks; };
    serve(crossPointSync);
  }
  void TearDown() override { fakehttp::reset(); }

  static void serve(std::function<fakehttp::Response(const fakehttp::Request&)> server) {
    fakehttp::onRequest = [server = std::move(server)](const fakehttp::Request& request) {
      fakehttp::responses.push_back(server(request));
    };
  }

  // The two statistics steps and a book step that always works.
  syncProcess::Report run(const Trigger trigger = Trigger::WAKE_SPLASH) {
    fakehttp::requests.clear();
    auto stats = statsSteps::contextFor(trigger, nullptr);
    auto context = syncProcess::contextFor(trigger, static_cast<uint32_t>(fake_arduino::ticks));
    context.stop = [](void* flag) { return *static_cast<bool*>(flag); };
    context.stopContext = &stop;
    context.onDated = onDated;
    context.onStep = onStep;
    syncProcess::Steps steps;
    steps.statsUp = statsSteps::up(stats);
    steps.book = {[](void*, const syncProcess::StepInput&) { return syncProcess::StepResult{Status::DONE}; }, nullptr,
                  bookNeedsWifi ? uint8_t{syncProcess::NEED_WIFI} : uint8_t{0}};
    steps.statsDown = statsSteps::down(stats);
    return syncProcess::run(context, steps);
  }

  // The book step needs no network here, so only a statistics step can make the run join.
  syncProcess::Report runStatsOnly() {
    bookNeedsWifi = false;
    return run();
  }

  static void expectSkipped(const syncProcess::Report& report, const Skip why) {
    for (const StepId id : {StepId::STATS_UP, StepId::STATS_DOWN}) {
      EXPECT_EQ(report[id].status, Status::SKIPPED);
      EXPECT_EQ(report[id].skip, why);
    }
    EXPECT_EQ(report[StepId::BOOK].status, Status::DONE);
    EXPECT_EQ(report.outcome, Outcome::DONE);
    EXPECT_TRUE(statsSteps::lineHidden(report));
  }
};

TEST_F(StatsStepsTest, TheRunProbesWithTheNewestBookThenUploadsAndDownloads) {
  writeX4Log();
  const auto report = run();
  EXPECT_EQ(report[StepId::STATS_UP].status, Status::DONE);
  EXPECT_EQ(report[StepId::STATS_DOWN].status, Status::DONE);
  EXPECT_EQ(report.outcome, Outcome::DONE);
  EXPECT_FALSE(statsSteps::lineHidden(report));
  // One probe for both steps, then only the endpoints of the uploads and of StatsPull::download.
  EXPECT_EQ(urls(), joined(UPLOADS, DOWNLOADS));
  EXPECT_EQ(StatsPull::state(), State::OK);
}

TEST_F(StatsStepsTest, RunsKeepTheCounterIdAndTheLogAndSendCumulativeSnapshots) {
  writeX4Log();
  const std::string log = fake::contents(LOG);
  EXPECT_EQ(run()[StepId::STATS_UP].status, Status::DONE);
  expectJson(bodyOf("PUT stats/counters/global"), fixture("put/counters_global_x4.json"));
  expectJson(bodyOf("PUT stats/counters/books"), fixture("put/counters_books_x4.json"));
  const std::string id = counterId();
  ASSERT_EQ(id.size(), 16u);
  EXPECT_EQ(fake::contents(LOG), log);

  // Nothing new to send.
  EXPECT_EQ(run()[StepId::STATS_UP].status, Status::DONE);
  EXPECT_EQ(urls(), joined({"GET " + PROBE}, DOWNLOADS));
  EXPECT_EQ(counterId(), id);
  EXPECT_EQ(fake::contents(LOG), log);

  // A new session: the snapshot holds the whole history again, under the same id.
  append(DOC_B, "Book \\\"B\\\"", at(DAY_2, 22), 100, 100, 200);
  const std::string longer = fake::contents(LOG);
  EXPECT_EQ(run()[StepId::STATS_UP].status, Status::DONE);
  JsonDocument first;
  JsonDocument sent;
  deserializeJson(first, fixture("put/counters_global_x4.json"));
  ASSERT_FALSE(deserializeJson(sent, bodyOf("PUT stats/counters/global")));
  EXPECT_EQ(sent["counter_id"], first["counter_id"]);
  EXPECT_EQ(sent["sessions"], 5);
  EXPECT_EQ(sent["seconds"], 2260);
  EXPECT_EQ(counterId(), id);
  EXPECT_EQ(fake::contents(LOG), longer);
}

TEST_F(StatsStepsTest, AnEmptyLogIsSkippedWithoutARequest) {
  for (const Trigger trigger : ALL_TRIGGERS) {
    expectSkipped(run(trigger), Skip::NOTHING_TO_DO);
    EXPECT_TRUE(fakehttp::requests.empty());
  }
  EXPECT_FALSE(Storage.exists(UploadState::PATH));
  EXPECT_EQ(StatsPull::state(), State::NO_SESSIONS);
}

TEST_F(StatsStepsTest, StockKosyncIsSkippedForEveryTrigger) {
  writeX4Log();
  const std::string log = fake::contents(LOG);
  serve(stockKosync);
  for (const Trigger trigger : ALL_TRIGGERS) {
    expectSkipped(run(trigger), Skip::UNSUPPORTED);
    // The probe, and the same GET again to learn why. The down step asks nothing and the server gets no reading data.
    EXPECT_EQ(urls(), (Urls{"GET " + PROBE, "GET " + PROBE}));
  }
  EXPECT_FALSE(Storage.exists(UploadState::PATH));
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(StatsPull::state(), State::UNSUPPORTED);
}

TEST_F(StatsStepsTest, AKosyncProfileOrNoAccountIsSkippedWithoutARequest) {
  writeX4Log();
  syncCredentials.serverType = KOReaderServerType::KOSYNC;
  expectSkipped(run(), Skip::UNSUPPORTED);
  syncCredentials.credentials = false;
  expectSkipped(run(), Skip::NO_ACCOUNT);
  EXPECT_TRUE(fakehttp::requests.empty());
}

TEST_F(StatsStepsTest, StatsEndpointsThatAnswer404AreSkippedAndAskedAgainByTheUserOnly) {
  writeX4Log();
  const std::string log = fake::contents(LOG);
  serve(withoutStats);
  expectSkipped(run(), Skip::UNSUPPORTED);
  const std::string id = counterId();

  expectSkipped(run(), Skip::UNSUPPORTED);
  for (const auto& url : urls()) {
    EXPECT_FALSE(startsWith(url, "PUT stats/counters/")) << url;
    EXPECT_NE(url, "GET stats/summary");
  }
  expectSkipped(run(Trigger::MANUAL), Skip::UNSUPPORTED);
  const Urls manual = urls();
  EXPECT_EQ(std::count(manual.begin(), manual.end(), "PUT stats/counters/global"), 1);
  EXPECT_EQ(std::count(manual.begin(), manual.end(), "GET stats/summary"), 1);
  EXPECT_EQ(counterId(), id);
  EXPECT_EQ(fake::contents(LOG), log);
}

TEST_F(StatsStepsTest, ServerErrorsAndARefusedSignInFail) {
  writeX4Log();
  for (const int status : {500, 401}) {
    serve([status](const fakehttp::Request&) { return fakehttp::Response{status, ""}; });
    const auto report = run();
    EXPECT_EQ(report[StepId::STATS_UP].status, Status::FAILED) << status;
    EXPECT_EQ(report[StepId::STATS_DOWN].status, Status::FAILED) << status;
    EXPECT_EQ(report.outcome, Outcome::FAILED);
    EXPECT_FALSE(statsSteps::lineHidden(report));
    EXPECT_EQ(StatsPull::state(), status == 401 ? State::SIGN_IN_FAILED : State::FAILED);
    // The down step asks again after an error, not after a refused sign-in.
    EXPECT_EQ(urls().size(), status == 401 ? 2u : 4u);
  }
}

TEST_F(StatsStepsTest, AStopEndsTheRequestUnderWayAndKeepsWhatWasAcknowledged) {
  writeX4Log();
  serve([this](const fakehttp::Request& request) {
    fakehttp::Response response = crossPointSync(request);
    if (shortUrl(request) == "PUT stats/counters/books") {
      stop = true;
      response.headerDelayMs = 3000;
    }
    return response;
  });
  const uint32_t before = static_cast<uint32_t>(fake_arduino::ticks);
  const auto report = run(Trigger::MANUAL);
  EXPECT_EQ(report.outcome, Outcome::CANCELLED);
  EXPECT_EQ(report[StepId::STATS_UP].status, Status::UNFINISHED);
  EXPECT_EQ(report[StepId::STATS_DOWN].status, Status::UNFINISHED);
  EXPECT_EQ(report.resumeAt, StepId::STATS_UP);
  EXPECT_EQ(urls(), UPLOADS);
  EXPECT_LT(static_cast<uint32_t>(fake_arduino::ticks) - before, 100u);

  // The next run sends only the snapshot that was not acknowledged.
  const std::string id = counterId();
  stop = false;
  serve(crossPointSync);
  EXPECT_EQ(run(Trigger::MANUAL).outcome, Outcome::DONE);
  EXPECT_EQ(urls(), joined({"GET " + PROBE, "PUT stats/counters/books"}, DOWNLOADS));
  EXPECT_EQ(counterId(), id);
}

TEST_F(StatsStepsTest, AStopDuringTheSessionsBuildsNoSnapshot) {
  writeX4Log();
  serve([this](const fakehttp::Request& request) {
    if (shortUrl(request) == "PUT stats/sessions") stop = true;
    return crossPointSync(request);
  });
  EXPECT_EQ(run()[StepId::STATS_UP].status, Status::UNFINISHED);
  EXPECT_EQ(urls(), (Urls{"GET " + PROBE, "PUT stats/sessions"}));
  EXPECT_FALSE(Storage.exists(StatsCache::PATH));
  EXPECT_FALSE(Storage.exists(UploadState::PATH));
}

TEST_F(StatsStepsTest, AStoppedDownloadIsUnfinishedAndDoesNotReplaceTheStoredState) {
  writeX4Log();
  ASSERT_EQ(run().outcome, Outcome::DONE);
  const std::string cache = fake::contents(StatsPull::PATH);
  for (const char* const last : {"GET stats/summary", "GET stats/overview"}) {
    stop = false;
    fake::add(StatsPull::PATH, cache);
    serve([this, last](const fakehttp::Request& request) {
      fakehttp::Response response = crossPointSync(request);
      if (shortUrl(request) == last) {
        stop = true;
        response.headerDelayMs = 3000;
      }
      return response;
    });
    const auto report = run();
    EXPECT_EQ(report[StepId::STATS_UP].status, Status::DONE);
    EXPECT_EQ(report[StepId::STATS_DOWN].status, Status::UNFINISHED);
    EXPECT_EQ(report.outcome, Outcome::STOPPED);
    EXPECT_EQ(urls().back(), last);
    EXPECT_EQ(StatsPull::state(), State::OK);
    if (std::string(last) == "GET stats/summary") EXPECT_EQ(fake::contents(StatsPull::PATH), cache);
  }
}

TEST_F(StatsStepsTest, TheLimitOfTheRunCutsTheStepsAndEachRequestGetsFiveSeconds) {
  writeX4Log();
  serve([](const fakehttp::Request& request) {
    fakehttp::Response response = crossPointSync(request);
    response.headerDelayMs = 4000;
    return response;
  });
  const uint32_t before = static_cast<uint32_t>(fake_arduino::ticks);
  const auto splash = run(Trigger::WAKE_SPLASH);
  EXPECT_EQ(splash[StepId::STATS_UP].status, Status::DONE);
  EXPECT_EQ(splash[StepId::STATS_DOWN].status, Status::UNFINISHED);
  EXPECT_EQ(splash.outcome, Outcome::UNFINISHED);
  EXPECT_EQ(splash.resumeAt, StepId::STATS_DOWN);
  EXPECT_LE(static_cast<uint32_t>(fake_arduino::ticks) - before, 20001u);
  for (const auto& request : fakehttp::requests) {
    EXPECT_GT(request.timeoutMs, 0u);
    EXPECT_LE(request.timeoutMs, SyncDeadline::REQUEST_LIMIT_MS);
  }

  // A manual run has no limit of its own.
  EXPECT_EQ(run(Trigger::MANUAL).outcome, Outcome::DONE);
  for (const auto& request : fakehttp::requests) EXPECT_EQ(request.timeoutMs, SyncDeadline::REQUEST_LIMIT_MS);
}

TEST_F(StatsStepsTest, APageOver32KiBIsStillDropped) {
  writeX4Log();
  serve([](const fakehttp::Request& request) {
    fakehttp::Response response = crossPointSync(request);
    if (shortUrl(request) == "GET stats/books") response.body.resize(32 * 1024, ' ');
    return response;
  });
  EXPECT_EQ(run()[StepId::STATS_DOWN].status, Status::DONE);
  StatsPull::Info info;
  ASSERT_TRUE(StatsPull::loadInfo(info));
  EXPECT_EQ(info.deviceCount, 1u);
  EXPECT_EQ(info.deviceBookCount, 0u);
}

// get/activity.json with one more finished book that no reader has a row or a title for.
fakehttp::Response withAnUntitledBook(const fakehttp::Request& request) {
  fakehttp::Response response = crossPointSync(request);
  if (shortUrl(request) == "GET stats/activity") {
    response.body.insert(
        response.body.find("{\"document\""),
        "{\"document\":\"b2c3d4e5f60718293a4b5c6d7e8f90a2\",\"percentage\":1,\"finished_at\":1790600000},");
  }
  return response;
}

TEST_F(StatsStepsTest, TheTitleLookupRunsLastAndItsOutcomeNeverChangesTheStep) {
  writeX4Log();
  const std::string log = fake::contents(LOG);
  serve(crossPointSync);
  ASSERT_EQ(run().outcome, Outcome::DONE);
  const std::string id = counterId();
  Urls expected = joined({"GET " + PROBE}, DOWNLOADS);
  expected.push_back("GET progress?limit=16");
  for (const int status : {404, 403, 401, 500}) {
    for (const Trigger trigger : ALL_TRIGGERS) {
      serve([status](const fakehttp::Request& request) {
        return startsWith(shortUrl(request), "GET progress") ? fakehttp::Response{status, ""}
                                                             : withAnUntitledBook(request);
      });
      const auto report = run(trigger);
      EXPECT_EQ(urls(), expected) << status;
      EXPECT_EQ(report[StepId::STATS_DOWN].status, Status::DONE) << status;
      EXPECT_EQ(report.outcome, Outcome::DONE) << status;
      EXPECT_FALSE(statsSteps::lineHidden(report));
      EXPECT_EQ(StatsPull::state(), State::OK);
    }
  }
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(counterId(), id);
}

TEST_F(StatsStepsTest, NothingToDoIsSkippedWithoutANetworkAndDoesNotJoin) {
  fake_wifi::reset();
  expectSkipped(runStatsOnly(), Skip::NOTHING_TO_DO);
  writeX4Log();
  syncCredentials.serverType = KOReaderServerType::KOSYNC;
  expectSkipped(runStatsOnly(), Skip::UNSUPPORTED);
  syncCredentials.credentials = false;
  expectSkipped(runStatsOnly(), Skip::NO_ACCOUNT);
  EXPECT_EQ(wifiJoin::joins, 0);

  syncCredentials = SyncCredentials{};
  EXPECT_EQ(runStatsOnly().outcome, Outcome::NO_WIFI);
  EXPECT_EQ(wifiJoin::joins, 1);
}

TEST_F(StatsStepsTest, AnEmptyLogStillWaitsForHeldSessions) {
  heldSessions::held = 1;
  // The dating of the run appends the held session, before the first statistics step.
  onDated = [](void*, const dating::Result&) { writeX4Log(); };
  const auto report = run();
  EXPECT_EQ(report[StepId::STATS_UP].status, Status::DONE);
  EXPECT_EQ(urls(), joined(UPLOADS, DOWNLOADS));

  // Nothing could be dated: still skipped, not failed.
  onDated = nullptr;
  fake::add(LOG, "");
  expectSkipped(run(), Skip::NOTHING_TO_DO);
}

TEST_F(StatsStepsTest, SessionsTheServerDoesNotStoreDoNotFailTheStepAndAreSentAgain) {
  writeX4Log();
  // An older server answers 200 and stores nothing; an error looks the same to the step.
  for (const int status : {200, 500}) {
    serve([status](const fakehttp::Request& request) {
      return shortUrl(request) == "PUT stats/sessions" ? fakehttp::Response{status, "{}"} : crossPointSync(request);
    });
    EXPECT_EQ(run().outcome, Outcome::DONE);
    EXPECT_NE(bodyOf("PUT stats/sessions"), "");
  }
  serve(crossPointSync);
  run();
  EXPECT_NE(bodyOf("PUT stats/sessions"), "");
  run();
  EXPECT_EQ(bodyOf("PUT stats/sessions"), "");
}

TEST_F(StatsStepsTest, TheHiddenLineStaysHiddenWhileTheDownStepRuns) {
  onStep = [](void*, const StepId step, const syncProcess::Report& report) {
    if (step > StepId::STATS_UP) EXPECT_TRUE(statsSteps::lineHidden(report)) << static_cast<int>(step);
  };
  expectSkipped(run(), Skip::NOTHING_TO_DO);
  writeX4Log();
  serve(stockKosync);
  expectSkipped(run(), Skip::UNSUPPORTED);
}

TEST(StatsLine, StaysWhenOneOfTheTwoStepsRan) {
  syncProcess::Report report;
  EXPECT_FALSE(statsSteps::lineHidden(report));
  // The earlier run did it: down is still to come.
  report.steps[static_cast<size_t>(StepId::STATS_UP)] = {Status::SKIPPED, Skip::EARLIER_RUN};
  EXPECT_FALSE(statsSteps::lineHidden(report));
  // Nothing to sync: hidden before down says so too.
  report.steps[static_cast<size_t>(StepId::STATS_UP)] = {Status::SKIPPED, Skip::UNSUPPORTED};
  EXPECT_TRUE(statsSteps::lineHidden(report));
  report.steps[static_cast<size_t>(StepId::STATS_DOWN)] = {Status::DONE};
  EXPECT_FALSE(statsSteps::lineHidden(report));
}

}  // namespace
