// The sync of the "Syncing device" page (SV2-24), called as the page calls it, against a scripted server: the order of
// the steps, the 20 s limit, a power press, the last book at a wake to Home, a kept position, what the page is told and
// how it must end. The radio, the clock, SNTP, the SD card, the HTTP client, the book and the renderer are fakes; so
// are clippingSync, bookmarkSync, the document id, the progress mapper and pluginevents::drain.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <CrossPointSettings.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalMemory.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <KOReaderDocumentId.h>
#include <Preferences.h>
#include <ProgressMapper.h>
#include <SecureHttpClient.h>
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
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/SplashRule.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/power/SyncAge.h"
#include "readingstats/sync/PendingPosition.h"
#include "readingstats/sync/SplashSync.h"
#include "readingstats/sync/StatsSteps.h"
#include "readingstats/sync/UploadState.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/ui/SyncSplashModel.h"
#include "sync/BookmarkSync.h"
#include "sync/SyncRequest.h"
#include "util/PluginEvents.h"

namespace {
constexpr unsigned long START = 100000;
constexpr uint32_t LIMIT = 20000;
constexpr unsigned long NO_STEP = ~0UL;
constexpr int64_t FLOOR = 1760000000;  // the raw clock after a power-on with a restored floor
constexpr int64_t TRUE_TIME = 1780000000;
const std::string DOC = "0123456789abcdef0123456789abcdef";
const std::string BOOK = "/books/a.epub";
const std::string BASE = "https://sync.test";
const std::string LOG = SessionLogReader::LOG_PATH;

struct Drain {
  size_t maxAttempts;
  pluginevents::DrainLimits limits;
  bool online;
  unsigned long at;
  size_t requestsBefore;
};
std::vector<Drain> drains;
uint32_t drainTakesMs = 0;  // a plugin host that does not answer
}  // namespace

// Link-level fakes. Each has the signature of the real function.
sleepPolicy::Board clockPolicy::board() { return sleepPolicy::Board::X4; }
std::string KOReaderDocumentId::calculate(const std::string&) { return DOC; }
std::string KOReaderDocumentId::calculateFromFilename(const std::string&) { return DOC; }
SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition&) {
  return {"/body/DocFragment[1]/body/p[1]", 0.5f};
}
// No spine or page, so the percentages decide which side is further.
CrossPointPosition ProgressMapper::toCrossPoint(const std::shared_ptr<Epub>&, const SavedProgressPosition&,
                                                GfxRenderer&, int, int, int) {
  return {5, 3, 12};
}
std::optional<CrossPointPosition> ProgressMapper::fromRichPosition(const std::shared_ptr<Epub>&,
                                                                   const KOReaderRichPosition&, GfxRenderer&, bool) {
  return std::nullopt;
}
bool clippingSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/clippings", doc);
}
bool bookmarkSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/bookmarks", doc);
}
void pluginevents::drain(GfxRenderer*, const size_t maxEvents, const DrainLimits limits) {
  drains.push_back({maxEvents, limits, WiFi.status() == WL_CONNECTED, fake_arduino::ticks, fakehttp::requests.size()});
  fake_arduino::ticks += drainTakesMs;
}

namespace {

using syncProcess::Outcome;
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

// A CrossPoint Sync server with everything, or a plain KOSync server that only has /syncs/progress.
struct Server {
  bool stock = false;
  uint32_t delayMs = 0;    // how long an answer under /api/ takes
  bool further = false;    // the book's record: 75%, or 25%; the page here is at 50%
  bool noRecords = false;  // the progress requests fail
} server;
std::vector<unsigned long> sentAt;  // the tick at which each request started

std::string pathOf(const std::string& url) {
  const std::string path = url.rfind(BASE, 0) == 0 ? url.substr(BASE.size()) : url;
  return path.substr(0, path.find('?'));
}

fakehttp::Response respond(const fakehttp::Request& request) {
  const std::string path = pathOf(request.url);
  if (path.rfind("/syncs/progress/", 0) == 0) {
    if (server.noRecords) return {-1, ""};
    return {200, std::string(R"({"progress":"x","percentage":)") + (server.further ? "0.75" : "0.25") +
                     R"(,"device":"d","device_id":"i","timestamp":5})"};
  }
  if (path == "/syncs/progress") return {200, "{}"};
  if (server.stock) return {404, fixture("auth/kosync_not_found.html")};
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
  fakehttp::Response response = respond(request);
  if (pathOf(request.url).rfind("/api/", 0) == 0) response.headerDelayMs = server.delayMs;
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
const Trace BOOK_STEP{PROGRESS_GET, PROGRESS_PUT, PROBE, "GET /fake/bookmarks"};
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

const std::string PROGRESS_BIN = "/.crosspoint/epub_1/progress.bin";
const std::string OLD_PAGE{3, 0, 7, 0, 20, 0};
using Kind = wakeSync::Continuation::Kind;

unsigned long powerAt = NO_STEP;  // the power button is down for one poll from this tick
bool powerPressed(void*) {
  if (powerAt == NO_STEP || fake_arduino::ticks < powerAt) return false;
  powerAt = NO_STEP;
  return true;
}

// What the page is told: "<step>:<status>" after each change.
std::vector<std::string> told;
std::vector<bool> toldBookHidden;
// The page itself, and how often it would be drawn after its first paint.
readingstats::SyncSplashModel page;
size_t redraws = 0;
size_t stepEnds() {
  return std::count_if(told.begin(), told.end(), [](const std::string& t) { return t.find(":running") == t.npos; });
}
void onStep(void*, const StepId step, const splashSync::Result& result) {
  static const char* const STEPS[] = {"clock", "up", "book", "down"};
  static const char* const STATUS[] = {"pending", "running", "done", "skipped", "failed", "unfinished"};
  EXPECT_EQ(fake_lock::held, 0) << "it may draw";
  EXPECT_FALSE(fake_gfx::lent());
  told.push_back(std::string(STEPS[static_cast<int>(step)]) + ":" +
                 STATUS[static_cast<int>(result.report[step].status)]);
  toldBookHidden.push_back(result.bookLineHidden);
  if (page.stepChanged(step, result, WiFi.status() == WL_CONNECTED)) ++redraws;
}

splashSync::Result wake(const bool toBook = true, const std::string& book = BOOK,
                        const sleepPolicy::Board board = sleepPolicy::Board::X4) {
  fakehttp::requests.clear();
  sentAt.clear();
  told.clear();
  toldBookHidden.clear();
  redraws = 0;
  page.start(toBook, splashSync::syncsBook(book), "A Book");
  GfxRenderer renderer;
  splashSync::Result result;
  splashSync::run({.renderer = renderer,
                   .bookPath = book,
                   .toBook = toBook,
                   .startedAt = static_cast<uint32_t>(fake_arduino::ticks),
                   .board = board,
                   .stop = powerPressed,
                   .onStep = onStep},
                  result);
  EXPECT_EQ(fake_lock::held, 0);
  EXPECT_FALSE(fake_gfx::lent());
  EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL);
  return result;
}

void expectSteps(const splashSync::Result& result, const Status clock, const Status up, const Status book,
                 const Status down) {
  EXPECT_EQ(result.report[StepId::CLOCK].status, clock);
  EXPECT_EQ(result.report[StepId::STATS_UP].status, up);
  EXPECT_EQ(result.report[StepId::BOOK].status, book);
  EXPECT_EQ(result.report[StepId::STATS_DOWN].status, down);
}

void askEveryTime() { syncCredentials.syncBehavior = KOReaderSyncBehavior::ASK_EVERY_TIME; }
bool keptQuestion() {
  pendingPosition::RemotePosition remote;
  return pendingPosition::loadRemote(DOC, remote) && remote.percentage == 0.75f;
}
void outOfRange() { fake_wifi::inRange.clear(); }
void nextWake() {
  fake_arduino::ticks += 100000;
  stepAt = fake_arduino::ticks + 3000;
}

class SplashSyncTest : public ::testing::Test {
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
    stepAt = START + 3000;  // the scan and the join come first
    requestsAtTime = 0;
    fakehttp::reset();
    fakehttp::onRequest = answer;
    fakehttp::onTick = [] { ++fake_arduino::ticks; };
    server = Server{};
    syncCredentials = SyncCredentials{};
    fake_heap::freeBytes = 200000;
    fake_heap::largestBlockBytes = 100000;
    fake_lock::held = 0;
    fake_gfx::loansOpened = fake_gfx::loansClosed = 0;
    drains.clear();
    drainTakesMs = 0;
    syncCredentials.syncBehavior = KOReaderSyncBehavior::SMART;
    powerAt = NO_STEP;
    fake::add(BOOK, "book");
    fake::add(PROGRESS_BIN, OLD_PAGE);
    fake_epub::reset();
  }
  void TearDown() override {
    dating::setPublished(nullptr);
    fake_arduino::onDelay = nullptr;
    fakehttp::reset();
  }
};

TEST_F(SplashSyncTest, OneRunAsksForTheTimeThenSendsStatisticsThenTheBookThenFetchesStatistics) {
  queueSession();
  hold(FLOOR + 100);

  const splashSync::Result result = wake();

  expectSteps(result, Status::DONE, Status::DONE, Status::DONE, Status::DONE);
  EXPECT_EQ(result.report.outcome, Outcome::DONE);
  EXPECT_EQ(result.continuation.kind, Kind::NONE);
  EXPECT_EQ(stepAt, NO_STEP);
  EXPECT_EQ(requestsAtTime, 0u) << "network time before the first request";
  Trace expected = UP;
  expected.insert(expected.end(), BOOK_STEP.begin(), BOOK_STEP.end());
  const Trace all = trace();
  ASSERT_GT(all.size(), expected.size());
  EXPECT_EQ(Trace(all.begin(), all.begin() + expected.size()), expected);
  for (size_t i = expected.size(); i < all.size(); ++i) EXPECT_EQ(all[i].rfind(DOWN_PREFIX, 0), 0u) << all[i];
  EXPECT_EQ(heldSessions::count(), 0u);
  const std::vector<int64_t> starts = loggedStarts();
  ASSERT_EQ(starts.size(), 2u);
  EXPECT_EQ(starts.back(), FLOOR + 100 + (TRUE_TIME - (FLOOR + 1000))) << "dated with the new time, before the upload";
  EXPECT_NE(bodyOf(SESSIONS).find("\"started_at\":" + std::to_string(starts.back()) + ","), std::string::npos);
}

TEST_F(SplashSyncTest, EachStepIsToldWhenItStartsAndWhenItEnds) {
  queueSession();
  wake();
  EXPECT_EQ(told, (Trace{"clock:running", "clock:done", "up:running", "up:done", "book:running", "book:done",
                         "down:running", "down:done"}));

  nextWake();
  server.stock = true;
  server.noRecords = true;
  const splashSync::Result stock = wake(false, "");
  EXPECT_EQ(told, (Trace{"clock:running", "clock:done", "up:running", "up:skipped", "book:skipped", "down:running",
                         "down:skipped"}));
  EXPECT_TRUE(statsSteps::lineHidden(stock.report));

  nextWake();
  server.stock = false;
  wake();
  EXPECT_NE(std::find(told.begin(), told.end(), "book:failed"), told.end());
}

TEST_F(SplashSyncTest, ThePageIsDrawnOnceForEachStepThatEnds) {
  queueSession();
  wake();
  EXPECT_EQ(stepEnds(), 4u);
  EXPECT_EQ(redraws + 1, stepEnds()) << "the last step ends with the result";

  // Without a network every step fails at once: the result is the only new picture.
  nextWake();
  outOfRange();
  const splashSync::Result failed = wake();
  EXPECT_EQ(failed.report.outcome, Outcome::NO_WIFI);
  EXPECT_EQ(stepEnds(), 4u);
  EXPECT_EQ(redraws, 0u);

  // A power press: the page is not drawn for the steps it cut.
  nextWake();
  fake_wifi::inRange = {{"A", -50}};
  powerAt = fake_arduino::ticks + 100;
  EXPECT_EQ(wake().report.outcome, Outcome::STOPPED);
  EXPECT_EQ(redraws, 0u);

  // Without a book: the statistics line stays the current one after the clock.
  nextWake();
  powerAt = NO_STEP;
  EXPECT_EQ(wake(true, "").report.outcome, Outcome::DONE);
  EXPECT_EQ(redraws, 1u);
  nextWake();
  outOfRange();
  EXPECT_EQ(wake(true, "").report.outcome, Outcome::NO_WIFI);
  EXPECT_EQ(redraws, 0u);
}

TEST_F(SplashSyncTest, AfterTwentySecondsNothingStartsAndTheNextRunSendsWhatWasLeft) {
  queueSession();
  fake_wifi::joinAfter["A"] = 9000;
  stepAt = START + 11000;
  server.delayMs = 4900;

  const splashSync::Result cut = wake();

  expectSteps(cut, Status::DONE, Status::UNFINISHED, Status::UNFINISHED, Status::UNFINISHED);
  EXPECT_EQ(cut.report.outcome, Outcome::UNFINISHED);
  EXPECT_EQ(std::find(told.begin(), told.end(), "book:running"), told.end());
  ASSERT_FALSE(sentAt.empty());
  for (const unsigned long at : sentAt) EXPECT_LT(at, START + LIMIT);
  for (const auto& request : fakehttp::requests) {
    EXPECT_GT(request.timeoutMs, 0u);
    EXPECT_LE(request.timeoutMs, 5000u) << "one request";
  }
  EXPECT_LE(fake_arduino::ticks, START + LIMIT + 200);

  server = Server{};
  fake_wifi::joinAfter["A"] = 300;
  nextWake();
  EXPECT_EQ(wake().report.outcome, Outcome::DONE);
  EXPECT_EQ(sent(BOOKS), 1u);
  EXPECT_EQ(sent(PROGRESS_PUT), 1u);
}

TEST_F(SplashSyncTest, ANetworkWithoutTimeCostsFiveSecondsAndTheOtherStepsStillRun) {
  queueSession();
  stepAt = NO_STEP;

  const splashSync::Result result = wake();

  expectSteps(result, Status::UNFINISHED, Status::DONE, Status::DONE, Status::DONE);
  ASSERT_FALSE(sentAt.empty());
  EXPECT_GE(sentAt.front(), START + splashRun::TIME_WAIT_MS);
  EXPECT_LT(sentAt.front(), START + splashRun::TIME_WAIT_MS + 2500);
}

TEST_F(SplashSyncTest, APowerPressEndsTheRunAndTheTargetOpensWithoutAQuestion) {
  // In the join, in the wait for the time, and in a request.
  for (const unsigned long at : {150ul, 1500ul, 4000ul}) {
    SCOPED_TRACE(at);
    SetUp();
    queueSession();
    stepAt = START + 2500;
    server.delayMs = 4000;
    powerAt = START + at;

    const splashSync::Result result = wake();

    EXPECT_EQ(result.report.outcome, Outcome::STOPPED);
    EXPECT_EQ(result.continuation.kind, Kind::NONE);
    EXPECT_LT(fake_arduino::ticks, START + at + 300);
    EXPECT_EQ(sent(PROGRESS_GET), 0u);
    EXPECT_EQ(fake::contents(PROGRESS_BIN), OLD_PAGE);
  }
}

TEST_F(SplashSyncTest, AQuestionFoundBeforeThePowerPressIsKeptForTheBook) {
  queueSession();
  askEveryTime();
  server.further = true;
  fakehttp::onRequest = [](const fakehttp::Request& request) {
    answer(request);
    if (request.method + " " + pathOf(request.url) == DOWN_PREFIX + "summary") powerAt = fake_arduino::ticks;
  };

  const splashSync::Result result = wake();

  EXPECT_EQ(result.report.outcome, Outcome::STOPPED);
  EXPECT_EQ(result.report[StepId::BOOK].status, Status::DONE);
  EXPECT_EQ(result.continuation.kind, Kind::KEPT);
  EXPECT_TRUE(keptQuestion());
  EXPECT_EQ(fake::contents(PROGRESS_BIN), OLD_PAGE);
}

TEST_F(SplashSyncTest, AWakeToHomeSyncsTheLastBookAndKeepsAQuestionThatTheWakeIntoTheBookAsks) {
  queueSession();
  askEveryTime();
  server.further = true;

  const splashSync::Result home = wake(/*toBook=*/false);

  expectSteps(home, Status::DONE, Status::DONE, Status::DONE, Status::DONE);
  EXPECT_FALSE(home.bookLineHidden);
  EXPECT_EQ(home.continuation.kind, Kind::KEPT);
  EXPECT_TRUE(keptQuestion());
  EXPECT_EQ(fake::contents(PROGRESS_BIN), OLD_PAGE);

  // With a network, and with none: then the kept record alone is asked about.
  for (const bool online : {true, false}) {
    SCOPED_TRACE(online);
    nextWake();
    if (!online) outOfRange();
    const splashSync::Result book = wake();
    EXPECT_EQ(book.report.outcome, online ? Outcome::DONE : Outcome::NO_WIFI);
    EXPECT_EQ(fakehttp::requests.empty(), !online);
    ASSERT_EQ(book.continuation.kind, Kind::ASK);
    EXPECT_EQ(book.continuation.remote.percentage, 0.75f);
    EXPECT_EQ(book.continuation.localPercentage, 0.5f);
    EXPECT_TRUE(keptQuestion()) << "until it is answered";
  }
  outOfRange();
  EXPECT_EQ(wake(/*toBook=*/false).continuation.kind, Kind::NONE);
  EXPECT_TRUE(keptQuestion()) << "a wake to Home without a network leaves it";
}

TEST_F(SplashSyncTest, SmartSyncMovesTheLastBookAlsoAtAWakeToHome) {
  queueSession();
  server.further = true;

  const splashSync::Result home = wake(/*toBook=*/false);

  EXPECT_EQ(home.continuation.kind, Kind::MOVED);
  EXPECT_EQ(home.continuation.localPercentage, 0.5f);
  EXPECT_EQ(home.continuation.remote.percentage, 0.75f);
  EXPECT_NE(fake::contents(PROGRESS_BIN), OLD_PAGE);
  pendingPosition::Move move;
  EXPECT_TRUE(pendingPosition::loadMove(DOC, move)) << "Go back is offered";
}

TEST_F(SplashSyncTest, WithoutABookToSyncTheStepIsSkippedAndItsLineIsHidden) {
  struct Case {
    const char* name;
    std::string path;
    bool account;
  };
  for (const Case& c : {Case{"none", "", true}, Case{"deleted", "/books/gone.epub", true},
                        Case{"another format", "/books/a.txt", true}, Case{"no account", BOOK, false}}) {
    SCOPED_TRACE(c.name);
    SetUp();
    queueSession();
    fake::add("/books/a.txt", "text");
    syncCredentials.credentials = c.account;

    const splashSync::Result result = wake(false, c.path);

    EXPECT_TRUE(result.bookLineHidden);
    ASSERT_FALSE(toldBookHidden.empty());
    EXPECT_TRUE(toldBookHidden.front()) << "known before the first step";
    EXPECT_EQ(result.report[StepId::BOOK].status, Status::SKIPPED);
    EXPECT_EQ(result.report[StepId::BOOK].skip, Skip::NO_BOOK);
    EXPECT_EQ(result.report[StepId::STATS_UP].status, c.account ? Status::DONE : Status::SKIPPED);
    EXPECT_EQ(result.report.outcome, Outcome::DONE);
    EXPECT_EQ(sent(PROGRESS_GET), 0u);
  }
}

TEST_F(SplashSyncTest, OnlyAConfirmedX4EndsWithARestart) {
  using sleepPolicy::Board;
  using splashSync::End;
  EXPECT_EQ(wake(true, BOOK, Board::X4).end, End::RESTART_KEEPING_SCREEN);
  nextWake();
  EXPECT_EQ(wake(true, BOOK, Board::Other).end, End::OPEN_DIRECTLY) << "the X3 and the X4 Pro";
  nextWake();
  EXPECT_EQ(wake(true, BOOK, Board::Unsure).end, End::OPEN_DIRECTLY) << "it can be an X3";
}

TEST_F(SplashSyncTest, TheThreeHoursCountFromTheEndOfTheRunWhateverItsOutcomeAlsoWhenTheClockMoved) {
  for (const bool chip : {true, false}) {
    for (const bool bookFails : {false, true}) {
      SCOPED_TRACE(std::to_string(chip) + std::to_string(bookFails));
      SetUp();
      queueSession();
      fake::keepsClock = !chip;
      fake::chipPresent = chip;
      fake::chipNow = 946684800;  // 2000-01-01: the chip lost its power
      server.noRecords = bookFails;
      ASSERT_TRUE(splashRun::start(true));

      EXPECT_EQ(wake().report.outcome, bookFails ? Outcome::FAILED : Outcome::DONE);

      splashRun::ended();
      EXPECT_LT(syncAge::seconds(), 60u);
      EXPECT_FALSE(splashRun::start(true));
      fake::chipNow += splashRule::INTERVAL_S;
      fake::rawTime += splashRule::INTERVAL_S;
      EXPECT_TRUE(splashRun::start(true));
      splashRun::ended();
    }
  }
}

TEST_F(SplashSyncTest, WithoutANetworkAChipWithoutTimeIsTriedAtTheNextWakeAndAChipWithTimeAfterThreeHours) {
  for (const bool timeSet : {false, true}) {
    SCOPED_TRACE(timeSet);
    SetUp();
    fake::chipPresent = true;
    fake::chipNow = timeSet ? TRUE_TIME : 946684800;
    SETTINGS.clockHasBeenSynced = timeSet;
    outOfRange();
    hold(FLOOR + 100);
    ASSERT_TRUE(splashRun::start(true));

    EXPECT_EQ(wake().report.outcome, Outcome::NO_WIFI);

    splashRun::ended();
    EXPECT_EQ(heldSessions::count(), 1u);
    EXPECT_EQ(splashRun::start(true), !timeSet);
    splashRun::ended();
  }
}

TEST_F(SplashSyncTest, PluginEventsGoAfterTheLastStepWithinTheLimitAndNotAfterAPowerPress) {
  queueSession();
  hold(FLOOR + 100);
  dating::setPublished([](const heldSessions::Held&, int64_t) {});
  wake();
  ASSERT_EQ(drains.size(), 1u);
  EXPECT_TRUE(drains[0].online);
  EXPECT_EQ(drains[0].requestsBefore, fakehttp::requests.size());
  EXPECT_LE(drains[0].limits.maxElapsedMs, 5000u);

  hold(TRUE_TIME + 100);
  nextWake();
  powerAt = fake_arduino::ticks + 1500;
  EXPECT_EQ(wake().report.outcome, Outcome::STOPPED);
  EXPECT_EQ(drains.size(), 1u);
}

TEST_F(SplashSyncTest, ARunChangesNeitherTheDatedLogNorTheCounterId) {
  queueSession();
  wake();  // makes the counter id
  queueSession(FLOOR - 4000);
  const std::string log = fake::contents(LOG);
  const std::string id = fake::contents(UploadState::PATH).substr(4, 16);
  ASSERT_EQ(id.size(), 16u);

  nextWake();
  expectSteps(wake(), Status::DONE, Status::DONE, Status::DONE, Status::DONE);

  EXPECT_EQ(sent(GLOBAL), 1u);
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH).substr(4, 16), id);
}

}  // namespace
