// The sync the user starts (SV2-17), through manualSync::run and StatsNetSession::refresh against a scripted server:
// the order of the steps, no overall limit, cancelling, the Wi-Fi pick and the plugin events. The radio, the clock,
// SNTP, the SD card, the HTTP client, the book and the renderer are fakes; so are clippingSync, bookmarkSync, the
// document id, the progress mapper and pluginevents::drain. The book step does what KOReaderSyncActivity does, without
// a screen.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <CrossPointSettings.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalMemory.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <KOReaderDocumentId.h>
#include <Preferences.h>
#include <ProgressMapper.h>
#include <SecureHttpClient.h>
#include <SyncDeadline.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "Dating.h"
#include "SessionLogReader.h"
#include "WifiCredentialStore.h"
#include "activities/RenderLock.h"
#include "clippings/ClippingSync.h"
#include "network/WifiJoin.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/sync/ManualSync.h"
#include "readingstats/sync/StatsNetSession.h"
#include "readingstats/sync/UploadState.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "sync/BookmarkSync.h"
#include "sync/SyncEngine.h"
#include "sync/SyncRequest.h"
#include "sync/WakeSync.h"
#include "util/PluginEvents.h"

namespace {
constexpr unsigned long NEVER = ~0UL;
constexpr unsigned long START = 100000;
constexpr unsigned long NO_STEP = ~0UL;
constexpr int64_t FLOOR = 1760000000;  // the raw clock after a power-on with a restored floor
constexpr int64_t TRUE_TIME = 1780000000;
const std::string DOC = "0123456789abcdef0123456789abcdef";
const std::string BOOK = "/books/a.epub";
const std::string BASE = "https://sync.test";
const std::string LOG = SessionLogReader::LOG_PATH;

struct Drain {
  GfxRenderer* renderer;
  size_t maxAttempts;
  uint32_t maxElapsedMs;
  bool online;
  size_t requestsBefore;
};
std::vector<Drain> drains;
}  // namespace

// Link-level fakes. Each has the signature of the real function.
sleepPolicy::Board clockPolicy::board() { return sleepPolicy::Board::X4; }
std::string KOReaderDocumentId::calculate(const std::string&) { return DOC; }
std::string KOReaderDocumentId::calculateFromFilename(const std::string&) { return DOC; }
SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition&) {
  return {"/body/DocFragment[1]/body/p[1]", 0.5f};
}
// The keep rules are tested in ../wake_sync.
bool wakeSync::keepForOpen(syncEngine::Pull&) { return true; }
bool clippingSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/clippings", doc);
}
bool bookmarkSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/bookmarks", doc);
}
void pluginevents::drain(GfxRenderer* renderer, const size_t maxEvents, const DrainLimits limits) {
  drains.push_back(
      {renderer, maxEvents, limits.maxElapsedMs, WiFi.status() == WL_CONNECTED, fakehttp::requests.size()});
}

namespace {

using manualSync::Outcome;
using syncProcess::Skip;
using syncProcess::Status;
using syncProcess::StepId;
using Trace = std::vector<std::string>;

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  EXPECT_FALSE(text.str().empty()) << name;
  return text.str();
}

bool stock = false;         // a plain KOSync server that only has /syncs/progress
bool unauthorized = false;  // the server answers 401 to everything
struct Slow {
  std::string request;  // "METHOD path"; its first occurrence answers late
  uint32_t delayMs = 0;
  uint32_t stopAfterMs = 0;  // 0: nobody presses Back
  bool used = false;
} slow;
unsigned long stopAt = NEVER;  // the tick from which the user wants to stop
size_t startedAfterStop = 0;
std::vector<unsigned long> sentAt;  // the tick at which each request started

std::string pathOf(const std::string& url) {
  const std::string path = url.rfind(BASE, 0) == 0 ? url.substr(BASE.size()) : url;
  return path.substr(0, path.find('?'));
}

fakehttp::Response respond(const fakehttp::Request& request) {
  const std::string path = pathOf(request.url);
  if (path.rfind("/syncs/progress/", 0) == 0) {
    return {200, R"({"progress":"x","percentage":0.25,"device":"d","device_id":"i","timestamp":5})"};
  }
  if (path == "/syncs/progress") return {200, "{}"};
  if (stock) return {404, fixture("auth/kosync_not_found.html")};
  if (path.rfind("/fake/", 0) == 0) return {200, "{}"};
  if (path.rfind("/api/v1/bookmarks/", 0) == 0) return {200, fixture("auth/probe_offered.json")};
  if (path == "/api/v1/stats/sessions") {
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
  if (path.rfind("/api/v1/stats/counters/", 0) == 0) return {200, fixture("auth/counters_ack.json")};
  if (path == "/api/v1/stats/summary") return {200, fixture("get/summary.json")};
  if (path == "/api/v1/stats/overview") return {200, fixture("get/overview.json")};
  if (path == "/api/v1/stats/activity") return {200, fixture("get/activity.json")};
  if (path == "/api/v1/stats/global") return {200, fixture("get/device_stats.json")};
  if (path == "/api/v1/stats/books") return {200, fixture("get/device_books_last_page.json")};
  return {404, ""};
}

void answer(const fakehttp::Request& request) {
  sentAt.push_back(fake_arduino::ticks);
  if (fake_arduino::ticks >= stopAt) ++startedAfterStop;
  fakehttp::Response response = respond(request);
  if (unauthorized) response = {401, fixture("auth/unauthorized.json")};
  if (!slow.used && request.method + " " + pathOf(request.url) == slow.request) {
    slow.used = true;
    response.headerDelayMs = slow.delayMs;
    if (slow.stopAfterMs != 0) stopAt = fake_arduino::ticks + slow.stopAfterMs;
  }
  fakehttp::responses.push_back(response);
}

Trace trace() {
  Trace out;
  for (const auto& request : fakehttp::requests) out.push_back(request.method + " " + pathOf(request.url));
  return out;
}
size_t sent(const std::string& what) {
  const Trace all = trace();
  return static_cast<size_t>(std::count(all.begin(), all.end(), what));
}
std::string bodyOf(const std::string& what) {
  for (const auto& request : fakehttp::requests) {
    if (request.method + " " + pathOf(request.url) == what) return request.body;
  }
  return {};
}

const std::string SESSIONS = "PUT /api/v1/stats/sessions";
const std::string GLOBAL = "PUT /api/v1/stats/counters/global";
const std::string BOOKS = "PUT /api/v1/stats/counters/books";
const std::string PROGRESS_GET = "GET /syncs/progress/" + DOC;
const std::string PROGRESS_PUT = "PUT /syncs/progress";
const std::string PROBE = "GET /api/v1/bookmarks/" + DOC;
const Trace UP{PROBE, SESSIONS, GLOBAL, BOOKS};
const Trace BOOK_STEP{PROBE, "GET /fake/bookmarks", PROGRESS_GET, PROGRESS_PUT};
const std::string DOWN_PREFIX = "GET /api/v1/stats/";

unsigned long stepAt = NO_STEP;  // SNTP answers when the fake clock reaches this tick
size_t requestsAtTime = 0;       // requests sent before it did
void sntpTask(const unsigned long ticks) {
  if (stepAt == NO_STEP || ticks < stepAt) return;
  stepAt = NO_STEP;
  requestsAtTime = fakehttp::requests.size();
  const int64_t before = fake::rawTime;
  timeSource::beginStep();
  fake::now = TRUE_TIME;
  fake::rawTime = TRUE_TIME;
  timeSource::recordStep(before, TRUE_TIME);
}

void queueSession(const int64_t start = FLOOR - 5000) {
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + DOC + "\",\"start\":" + std::to_string(start) +
                     ",\"secs\":60,\"tz\":0,\"from\":0,\"to\":10,\"title\":\"Book\"}\n");
}

// A session read before the device knew the time.
void hold(const int64_t raw) {
  heldSessions::Held held;
  held.rawStart = raw;
  held.span = timeSource::snapshot().span;
  held.rawEnd = raw + 60;
  held.seconds = 60;
  held.pages = 5;
  held.startBp = 10;
  held.endBp = 20;
  heldSessions::docFromHex(DOC.c_str(), held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book");
  snprintf(held.path, sizeof(held.path), "%s", BOOK.c_str());
  ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED);
}

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  if (!reader.open(0)) return out;
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session.start);
  return out;
}

bool stopRequested(void*) { return fake_arduino::ticks >= stopAt; }

void (*beforeBook)() = nullptr;

// KOReaderSyncActivity::syncBook without the screen.
syncProcess::StepResult syncBook(void*, const syncProcess::StepInput&) {
  if (beforeBook) beforeBook();
  const syncEngine::Pull pulled = syncEngine::pull(BOOK, false);
  if (pulled.result != KOReaderSyncClient::OK) return {Status::FAILED};
  const KOReaderProgress progress = syncEngine::localProgress(
      pulled.documentHash, BOOK, nullptr, CrossPointPosition{3, 7, 20}, {"/body/DocFragment[1]/body/p[1]", 0.5f});
  return {syncEngine::push(progress) == KOReaderSyncClient::OK ? Status::DONE : Status::FAILED};
}

struct Screen {
  std::vector<StepId> steps;  // of every onStep call
  StepId slowStep = StepId::CLOCK;
  uint32_t slowStepMs = 0;  // added to the clock when slowStep starts
};

void onStep(void* const context, const StepId step, const syncProcess::Report& report) {
  if (!context) return;
  auto& screen = *static_cast<Screen*>(context);
  screen.steps.push_back(step);
  if (step == screen.slowStep && report[step].status == Status::RUNNING) fake_arduino::ticks += screen.slowStepMs;
}

void forget() {
  fakehttp::requests.clear();
  sentAt.clear();
  stopAt = NEVER;
  startedAfterStop = 0;
  slow = {};
}

manualSync::Result syncNow(const bool withBook = true, Screen* screen = nullptr) {
  GfxRenderer renderer;
  manualSync::Options options{.renderer = renderer};
  if (withBook) options.book = syncBook;
  options.onStep = onStep;
  options.context = screen;
  options.stop = stopRequested;
  const manualSync::Result result = manualSync::run(options);
  EXPECT_EQ(fake_lock::held, 0);
  EXPECT_FALSE(fake_gfx::lent());
  return result;
}

StatsPull::State refresh() {
  GfxRenderer renderer;
  return StatsNetSession::refresh(renderer, stopRequested, nullptr);
}

void expectSteps(const manualSync::Result& result, const Status up, const Status book, const Status down) {
  EXPECT_EQ(result.report[StepId::STATS_UP].status, up);
  EXPECT_EQ(result.report[StepId::BOOK].status, book);
  EXPECT_EQ(result.report[StepId::STATS_DOWN].status, down);
}

class ManualSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_wifi::reset();
    fake_store::saved = {{"A", "pw"}};
    fake_store::last.clear();
    fake_wifi::inRange = {{"A", -50}};
    fake_wifi::joinAfter["A"] = 300;
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::keepsClock = false;
    fake::chipPresent = false;
    fake::chipNow = 0;
    fake::now = FLOOR;
    fake::rawTime = FLOOR + 1000;
    SETTINGS = CrossPointSettings{};
    fake_battery::known = true;
    fake_battery::percent = 50;
    fake_battery::reads = 0;
    timeSource::detail::pending = timeSource::PendingRecord{};
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    manualClock::detail::reset();
    dating::setPublished(nullptr);
    fake_arduino::ticks = START;
    fake_arduino::onDelay = sntpTask;
    fake_sntp::enabled = true;
    fake_sntp::onRestart = nullptr;
    stepAt = START + 1000;
    requestsAtTime = 0;
    fakehttp::reset();
    fakehttp::onRequest = answer;
    fakehttp::onTick = [] { ++fake_arduino::ticks; };
    stock = false;
    unauthorized = false;
    sentAt.clear();
    syncCredentials = SyncCredentials{};
    fake_heap::freeBytes = 200000;
    fake_heap::largestBlockBytes = 100000;
    fake_lock::held = 0;
    fake_gfx::loansOpened = fake_gfx::loansClosed = 0;
    drains.clear();
    stopAt = NEVER;
    startedAfterStop = 0;
    slow = {};
    beforeBook = nullptr;
    fake::add(fake_epub::cachePath + "/progress.bin", std::string(6, '\0'));
    fake_epub::reset();
  }
  void TearDown() override {
    dating::setPublished(nullptr);
    fake_arduino::onDelay = nullptr;
    fakehttp::reset();
  }
};

TEST_F(ManualSyncTest, AsksForTheTimeThenSendsStatisticsThenTheBookThenFetchesStatistics) {
  for (const bool withBook : {true, false}) {
    SCOPED_TRACE(withBook);
    SetUp();
    queueSession();

    const manualSync::Result result = syncNow(withBook);

    EXPECT_EQ(result.outcome, Outcome::DONE);
    EXPECT_EQ(result.downloaded, StatsPull::State::OK);
    EXPECT_EQ(result.report[StepId::CLOCK].status, Status::DONE);
    expectSteps(result, Status::DONE, withBook ? Status::DONE : Status::SKIPPED, Status::DONE);
    if (!withBook) EXPECT_EQ(result.report[StepId::BOOK].skip, Skip::NO_BOOK);
    EXPECT_EQ(stepAt, NO_STEP);
    EXPECT_EQ(requestsAtTime, 0u) << "network time before the first request";
    Trace first = UP;
    if (withBook) first.insert(first.end(), BOOK_STEP.begin(), BOOK_STEP.end());
    const Trace all = trace();
    ASSERT_GT(all.size(), first.size());
    EXPECT_EQ(Trace(all.begin(), all.begin() + first.size()), first);
    for (size_t i = first.size(); i < all.size(); ++i) EXPECT_EQ(all[i].rfind(DOWN_PREFIX, 0), 0u) << all[i];
    EXPECT_EQ(sent(SESSIONS), 1u);
    EXPECT_EQ(sent(GLOBAL), 1u);
    EXPECT_EQ(sent(BOOKS), 1u);
    EXPECT_EQ(sent(PROGRESS_PUT), withBook ? 1u : 0u);
  }
}

TEST_F(ManualSyncTest, AWholeRunKeepsTheSessionLogAndTheCounterId) {
  queueSession();
  expectSteps(syncNow(), Status::DONE, Status::DONE, Status::DONE);
  const std::string counterId = fake::contents(UploadState::PATH).substr(4, 16);
  ASSERT_EQ(counterId.size(), 16u);
  queueSession(FLOOR - 4000);
  const std::string log = fake::contents(LOG);
  forget();
  stepAt = fake_arduino::ticks + 1000;
  expectSteps(syncNow(), Status::DONE, Status::DONE, Status::DONE);
  EXPECT_EQ(sent(SESSIONS), 1u);
  EXPECT_EQ(sent(GLOBAL), 1u);
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH).substr(4, 16), counterId);
}

TEST_F(ManualSyncTest, ARunHasNoOverallLimit) {
  constexpr uint32_t ELEVEN_MINUTES = 11 * 60 * 1000;
  for (const bool slowBook : {true, false}) {
    SCOPED_TRACE(slowBook);
    SetUp();
    queueSession();
    Screen screen;
    if (slowBook) {
      beforeBook = [] { fake_arduino::ticks += ELEVEN_MINUTES; };
    } else {
      screen.slowStep = StepId::STATS_UP;
      screen.slowStepMs = ELEVEN_MINUTES;
    }

    const manualSync::Result result = syncNow(true, &screen);

    EXPECT_GT(fake_arduino::ticks, START + ELEVEN_MINUTES);
    EXPECT_EQ(result.outcome, Outcome::DONE);
    expectSteps(result, Status::DONE, Status::DONE, Status::DONE);
    EXPECT_EQ(sent(PROGRESS_PUT), 1u);
  }
}

TEST_F(ManualSyncTest, BackAbortsTheRequestAndTheNextRunSendsOnlyWhatWasNotAcknowledged) {
  struct Case {
    std::string during;
    size_t sessions, global, books;  // sent again by the next run
  };
  const Case cases[] = {{SESSIONS, 1, 1, 1},
                        {GLOBAL, 0, 1, 1},
                        {BOOKS, 0, 0, 1},
                        {"GET /fake/bookmarks", 0, 0, 0},
                        {PROGRESS_GET, 0, 0, 0},
                        {PROGRESS_PUT, 0, 0, 0},
                        {"GET /api/v1/stats/summary", 0, 0, 0}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.during);
    SetUp();
    queueSession();
    syncNow();  // makes the counter id
    queueSession(FLOOR - 4000);
    forget();
    stepAt = fake_arduino::ticks + 1000;
    const std::string log = fake::contents(LOG);
    const std::string id = fake::contents(UploadState::PATH).substr(4, 16);
    ASSERT_EQ(id.size(), 16u);
    slow = {c.during, 4000, 200};

    const manualSync::Result cancelled = syncNow();

    EXPECT_EQ(cancelled.outcome, Outcome::CANCELLED);
    ASSERT_FALSE(sentAt.empty());
    EXPECT_EQ(trace().back(), c.during);
    EXPECT_EQ(startedAfterStop, 0u);
    EXPECT_LT(fake_arduino::ticks - sentAt.back(), 1000u) << "the slow answer was not waited for";
    EXPECT_EQ(fake::contents(LOG), log);
    EXPECT_EQ(fake::contents(UploadState::PATH).substr(4, 16), id);
    EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL);

    forget();
    stepAt = fake_arduino::ticks + 1000;
    const manualSync::Result next = syncNow();

    EXPECT_EQ(next.outcome, Outcome::DONE);
    EXPECT_EQ(sent(SESSIONS), c.sessions);
    EXPECT_EQ(sent(GLOBAL), c.global);
    EXPECT_EQ(sent(BOOKS), c.books);
    EXPECT_EQ(sent(PROGRESS_PUT), 1u);
    EXPECT_EQ(fake::contents(LOG), log);
    EXPECT_EQ(fake::contents(UploadState::PATH).substr(4, 16), id);
  }
}

TEST_F(ManualSyncTest, ASlowRequestIsCutAfterFiveSecondsAndTheRunGoesOn) {
  queueSession();
  slow = {SESSIONS, 60000};

  const manualSync::Result result = syncNow();

  const Trace all = trace();
  const size_t at = static_cast<size_t>(std::find(all.begin(), all.end(), SESSIONS) - all.begin());
  ASSERT_LT(at + 1, all.size());
  EXPECT_NEAR(static_cast<double>(sentAt[at + 1] - sentAt[at]), SyncDeadline::REQUEST_LIMIT_MS, 50);
  EXPECT_EQ(result.outcome, Outcome::DONE);
  EXPECT_EQ(sent(GLOBAL), 1u);
  EXPECT_EQ(sent(PROGRESS_PUT), 1u);
}

TEST_F(ManualSyncTest, WithoutAnAccountNothingRuns) {
  syncCredentials.credentials = false;
  queueSession();
  Screen screen;

  EXPECT_EQ(syncNow(true, &screen).outcome, Outcome::NO_ACCOUNT);
  EXPECT_EQ(refresh(), StatsPull::State::NOT_SET_UP);

  EXPECT_TRUE(screen.steps.empty());
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_EQ(fake_wifi::touches, 0);
}

TEST_F(ManualSyncTest, JoinsTheLastNetworkThenOneOtherWithoutAScan) {
  struct Case {
    const char* joinable;
    std::vector<std::string> begins;
    Outcome outcome;
  };
  const Case cases[] = {
      {"B", {"B"}, Outcome::DONE}, {"A", {"B", "A"}, Outcome::DONE}, {"C", {"B", "A"}, Outcome::NO_WIFI}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.joinable);
    SetUp();
    queueSession();
    fake_store::saved = {{"A", "pw"}, {"B", "pw"}, {"C", "pw"}};
    fake_store::last = "B";
    fake_wifi::joinAfter = {{c.joinable, 300}};
    // Network time answers only after a join.
    if (c.begins.size() > 1) stepAt = START + wifiJoin::NETWORK_TIMEOUT_MS + 1000;

    EXPECT_EQ(syncNow().outcome, c.outcome);

    EXPECT_EQ(fake_wifi::begins(), c.begins);
    EXPECT_EQ(fake_wifi::scanStarts, 0);
    EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL) << "a connection the run made is turned off";
  }
}

TEST_F(ManualSyncTest, WithoutASavedNetworkNothingIsRecorded) {
  queueSession();
  fake_store::saved.clear();

  EXPECT_EQ(syncNow().outcome, Outcome::NO_WIFI);
  EXPECT_EQ(refresh(), StatsPull::State::FAILED);

  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_FALSE(Storage.exists(StatsPull::PATH));
  EXPECT_EQ(StatsPull::state(), StatsPull::State::NEVER_SYNCED);
}

TEST_F(ManualSyncTest, AConnectionThatWasAlreadyUpStaysUp) {
  queueSession();
  fake_wifi::joining = true;
  fake_wifi::joiningSsid = "A";
  fake_wifi::joinAfter["A"] = 0;

  EXPECT_EQ(syncNow().outcome, Outcome::DONE);

  EXPECT_EQ(fake_wifi::touches, 0);
  EXPECT_EQ(WiFi.status(), WL_CONNECTED);
}

TEST_F(ManualSyncTest, AServerWithOnlyProgressGetsTheBookAndTheStatisticsAreSkipped) {
  for (const bool kosync : {true, false}) {
    SCOPED_TRACE(kosync);
    SetUp();
    queueSession();
    stock = true;
    if (kosync) syncCredentials.serverType = KOReaderServerType::KOSYNC;

    const manualSync::Result result = syncNow();

    EXPECT_EQ(result.outcome, Outcome::DONE);
    expectSteps(result, Status::SKIPPED, Status::DONE, Status::SKIPPED);
    EXPECT_EQ(result.report[StepId::STATS_UP].skip, Skip::UNSUPPORTED);
    EXPECT_EQ(result.report[StepId::STATS_DOWN].skip, Skip::UNSUPPORTED);
    EXPECT_EQ(sent(PROGRESS_PUT), 1u);
    EXPECT_EQ(sent(SESSIONS), 0u);
  }
}

TEST_F(ManualSyncTest, RefreshOfAKosyncServerDoesNotUseWifi) {
  syncCredentials.serverType = KOReaderServerType::KOSYNC;
  queueSession();

  EXPECT_EQ(refresh(), StatsPull::State::UNSUPPORTED);

  EXPECT_EQ(fake_wifi::touches, 0);
  EXPECT_TRUE(fakehttp::requests.empty());
}

TEST_F(ManualSyncTest, AManualSyncRunsWithAutomaticSyncOff) {
  syncCredentials.syncOnSleep = false;
  queueSession();

  EXPECT_EQ(syncNow().outcome, Outcome::DONE);
  EXPECT_EQ(sent(SESSIONS), 1u);
  EXPECT_EQ(sent(PROGRESS_PUT), 1u);
}

TEST_F(ManualSyncTest, ACancelledRefreshShowsTheSavedState) {
  queueSession();
  EXPECT_EQ(refresh(), StatsPull::State::OK);
  queueSession(FLOOR - 4000);
  forget();
  slow = {PROBE, 4000, 200};
  stepAt = fake_arduino::ticks + 1000;

  EXPECT_EQ(refresh(), StatsPull::State::OK);

  EXPECT_EQ(fakehttp::requests.size(), 1u);
}

// The hub shows this time as "Synced 14:18".
TEST_F(ManualSyncTest, ARefreshCancelledAfterItsFirstAnswerKeepsTheTimeOfTheLastWholeOne) {
  queueSession();
  ASSERT_EQ(refresh(), StatsPull::State::OK);
  StatsPull::Info before;
  ASSERT_TRUE(StatsPull::loadInfo(before));
  ASSERT_NE(before.syncedAt, 0u);
  forget();
  fake::rawTime += 3600;  // no new network time in this run
  fake::now = fake::rawTime;
  slow = {"GET /api/v1/stats/overview", 4000, 200};

  EXPECT_EQ(refresh(), StatsPull::State::OK);

  EXPECT_EQ(trace().back(), "GET /api/v1/stats/overview");
  StatsPull::Info after;
  ASSERT_TRUE(StatsPull::loadInfo(after));
  EXPECT_GT(after.summaryAt, before.summaryAt) << "what was fetched is kept";
  EXPECT_EQ(after.syncedAt, before.syncedAt);
}

TEST_F(ManualSyncTest, RefreshReportsARejectedSignIn) {
  queueSession();
  unauthorized = true;

  EXPECT_EQ(refresh(), StatsPull::State::SIGN_IN_FAILED);
}

TEST_F(ManualSyncTest, RefreshRunsWithOrWithoutNetworkTimeAndSendsNoBook) {
  for (const bool arrives : {true, false}) {
    SCOPED_TRACE(arrives);
    SetUp();
    queueSession();
    if (!arrives) stepAt = NO_STEP;

    EXPECT_EQ(refresh(), StatsPull::State::OK);

    EXPECT_EQ(sent(PROGRESS_GET), 0u) << "a statistics screen has no book";
  }
}

TEST_F(ManualSyncTest, RefreshDatesAndSendsAHeldSessionWhenTheLogIsEmpty) {
  hold(FLOOR + 100);

  EXPECT_EQ(refresh(), StatsPull::State::OK);

  EXPECT_EQ(heldSessions::count(), 0u);
  ASSERT_EQ(loggedStarts().size(), 1u);
  EXPECT_NE(bodyOf(SESSIONS).find("\"started_at\":" + std::to_string(loggedStarts().back()) + ","), std::string::npos);
}

TEST_F(ManualSyncTest, PluginEventsOfDatedSessionsGoOutOnceAfterTheLastRequest) {
  struct Case {
    const char* name;
    bool held, hooked, cancel;
    size_t drains;
  };
  const Case cases[] = {{"announced", true, true, false, 1},
                        {"nothing held", false, true, false, 0},
                        {"nothing announced", true, false, false, 0},
                        {"cancelled", true, true, true, 0}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    queueSession();
    if (c.held) hold(FLOOR + 100);
    if (c.hooked) dating::setPublished([](const heldSessions::Held&, int64_t) {});
    if (c.cancel) slow = {"GET /api/v1/stats/summary", 4000, 200};

    syncNow();

    ASSERT_EQ(drains.size(), c.drains);
    if (c.drains == 0) continue;
    const Drain& drain = drains.front();
    EXPECT_EQ(drain.renderer, nullptr) << "no toasts";
    EXPECT_EQ(drain.maxAttempts, 4u);
    EXPECT_EQ(drain.maxElapsedMs, 5000u);
    EXPECT_TRUE(drain.online);
    EXPECT_EQ(drain.requestsBefore, fakehttp::requests.size());
  }
}

}  // namespace
