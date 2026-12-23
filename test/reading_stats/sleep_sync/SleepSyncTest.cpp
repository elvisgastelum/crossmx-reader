// The sync at sleep (SV2-14), called as src/main.cpp calls it, against a scripted server: the order of the steps, the
// 30 s limit, when it runs at all, the held sessions and the plugin events. The radio, the clock, SNTP, the SD card,
// the HTTP client, the book and the renderer are fakes; so are clippingSync, bookmarkSync, the document id, the
// progress mapper and pluginevents::drain.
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
#include "readingstats/sync/SleepSync.h"
#include "readingstats/sync/UploadState.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "sync/BookmarkSync.h"
#include "sync/SyncEngine.h"
#include "sync/SyncRequest.h"
#include "sync/WakeSync.h"

namespace {
constexpr unsigned long START = 100000;
constexpr uint32_t LIMIT = 30000;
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
  uint32_t delayMs = 0;   // how long a slow answer takes
  bool slowBook = false;  // slow: everything but the statistics paths; otherwise everything under /api/
} server;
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
  const std::string path = pathOf(request.url);
  const bool slow = server.slowBook ? path.rfind("/api/v1/stats/", 0) != 0 : path.rfind("/api/", 0) == 0;
  if (slow) response.headerDelayMs = server.delayMs;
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

void noteBook() { syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20}); }

sleepSync::Result sleepNow(const bool joinFailed = false, const uint32_t drainMs = 60000) {
  fakehttp::requests.clear();
  sentAt.clear();
  GfxRenderer renderer;
  const sleepSync::Result result = sleepSync::run(renderer, joinFailed, {4, drainMs});
  EXPECT_EQ(fake_lock::held, 0);
  EXPECT_FALSE(fake_gfx::lent());
  return result;
}

void expectSteps(const sleepSync::Result& result, const Status up, const Status book, const Status down) {
  ASSERT_TRUE(result.report.has_value());
  EXPECT_EQ((*result.report)[StepId::STATS_UP].status, up);
  EXPECT_EQ((*result.report)[StepId::BOOK].status, book);
  EXPECT_EQ((*result.report)[StepId::STATS_DOWN].status, down);
}

class SleepSyncTest : public ::testing::Test {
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
    server = Server{};
    syncCredentials = SyncCredentials{};
    fake_heap::freeBytes = 200000;
    fake_heap::largestBlockBytes = 100000;
    fake_lock::held = 0;
    fake_gfx::loansOpened = fake_gfx::loansClosed = 0;
    drains.clear();
    drainTakesMs = 0;
    fake::add(fake_epub::cachePath + "/progress.bin", std::string(6, '\0'));
    fake_epub::reset();
  }
  void TearDown() override {
    dating::setPublished(nullptr);
    fake_arduino::onDelay = nullptr;
    fakehttp::reset();
    if (syncEngine::sleepSyncPending()) syncEngine::syncOnSleep();  // the noted book is global
  }
};

TEST_F(SleepSyncTest, OneRunAsksForTheTimeThenSendsStatisticsThenTheBookThenFetchesStatistics) {
  queueSession();
  noteBook();

  const sleepSync::Result result = sleepNow();

  expectSteps(result, Status::DONE, Status::DONE, Status::DONE);
  EXPECT_EQ((*result.report)[StepId::CLOCK].status, Status::DONE);
  EXPECT_EQ(result.report->outcome, Outcome::DONE);
  EXPECT_EQ(result.dated, 0u);
  EXPECT_EQ(stepAt, NO_STEP);
  EXPECT_EQ(requestsAtTime, 0u) << "network time before the first request";
  const Trace all = trace();
  Trace first = UP;
  first.insert(first.end(), BOOK_STEP.begin(), BOOK_STEP.end());
  ASSERT_GT(all.size(), first.size());
  EXPECT_EQ(Trace(all.begin(), all.begin() + first.size()), first);
  for (size_t i = first.size(); i < all.size(); ++i) EXPECT_EQ(all[i].rfind(DOWN_PREFIX, 0), 0u) << all[i];
  EXPECT_EQ(sent(GLOBAL), 1u) << "one snapshot per sleep";
  EXPECT_EQ(sent(BOOKS), 1u);
  EXPECT_EQ(sent(SESSIONS), 1u);
  EXPECT_NE(bodyOf(SESSIONS).find("\"started_at\":" + std::to_string(FLOOR - 5000) + ","), std::string::npos);
  EXPECT_FALSE(syncEngine::sleepSyncPending());
  EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL);
}

TEST_F(SleepSyncTest, AfterThirtySecondsNoRequestStartsAndTheNextRunSendsWhatWasLeft) {
  struct Case {
    bool slowBook;
    Status up, book;
    StepId resumeAt;
  };
  // The join and the time take 18 s; then each slow answer takes 4.9 s.
  const Case cases[] = {{false, Status::UNFINISHED, Status::UNFINISHED, StepId::STATS_UP},
                        {true, Status::DONE, Status::UNFINISHED, StepId::BOOK}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.slowBook ? "book" : "statistics up");
    SetUp();
    queueSession();
    noteBook();
    fake_wifi::joinAfter["A"] = 9000;
    stepAt = START + 18000;
    server = {false, 4900, c.slowBook};

    const sleepSync::Result cut = sleepNow();

    expectSteps(cut, c.up, c.book, Status::UNFINISHED);
    EXPECT_EQ(cut.report->resumeAt, c.resumeAt);
    ASSERT_FALSE(sentAt.empty());
    for (const unsigned long at : sentAt) EXPECT_LT(at, START + LIMIT);
    for (const std::string& request : trace()) EXPECT_NE(request.rfind(DOWN_PREFIX + "summary", 0), 0u);
    EXPECT_EQ(sent(PROGRESS_PUT), 0u);
    if (c.up == Status::UNFINISHED) {
      EXPECT_EQ(sent(BOOKS), 0u);
      EXPECT_EQ(sent(PROGRESS_GET), 0u) << "no further step starts";
    }

    server = Server{};
    fake_arduino::ticks = START + 100000;
    stepAt = fake_arduino::ticks + 1000;
    noteBook();
    const sleepSync::Result next = sleepNow();

    expectSteps(next, Status::DONE, Status::DONE, Status::DONE);
    EXPECT_EQ(sent(PROGRESS_PUT), 1u);
    if (c.up == Status::UNFINISHED) EXPECT_EQ(sent(BOOKS), 1u);
  }
}

TEST_F(SleepSyncTest, WithAutomaticSyncOffOrUnreadableNothingHappens) {
  for (const bool unreadable : {false, true}) {
    SCOPED_TRACE(unreadable);
    SetUp();
    fake::add(KOReaderCredentialStore::getFilePath(), "{}");
    syncCredentials.syncOnSleep = unreadable;
    syncCredentials.readable = !unreadable;
    hold(FLOOR + 100);
    noteBook();

    const sleepSync::Result result = sleepNow();

    EXPECT_FALSE(result.report.has_value());
    EXPECT_EQ(fake_wifi::touches, 0);
    EXPECT_TRUE(fakehttp::requests.empty());
    EXPECT_EQ(heldSessions::count(), 1u);
    syncEngine::syncOnSleep();  // drop the book
  }
}

TEST_F(SleepSyncTest, TheBatteryAndAFailedJoinStopARunOnlyWithoutAConnection) {
  struct Case {
    const char* name;
    bool connected, joinFailed, known;
    int percent;
    bool runs;
  };
  const Case cases[] = {{"join failed", false, true, true, 50, false},
                        {"19%", false, false, true, 19, false},
                        {"20%", false, false, true, 20, true},
                        {"unreadable", false, false, false, 0, true},
                        {"connected", true, true, true, 5, true}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    queueSession();
    fake_battery::known = c.known;
    fake_battery::percent = static_cast<uint8_t>(c.percent);
    if (c.connected) {
      fake_wifi::joining = true;
      fake_wifi::joiningSsid = "A";
      fake_wifi::joinAfter["A"] = 0;
    }

    const sleepSync::Result result = sleepNow(c.joinFailed);

    EXPECT_EQ(result.report.has_value(), c.runs);
    EXPECT_EQ(!fakehttp::requests.empty(), c.runs);
    EXPECT_EQ(fake_wifi::begins().size(), c.runs && !c.connected ? 1u : 0u);
    if (c.connected) {
      EXPECT_EQ(fake_battery::reads, 0);
      EXPECT_EQ(fake_wifi::touches, 0);
    }
    if (!c.runs) EXPECT_EQ(fake_wifi::touches, 0);
  }
}

TEST_F(SleepSyncTest, AServerWithOnlyProgressGetsTheBookAndTheStatisticsAreSkipped) {
  for (const bool kosync : {true, false}) {
    SCOPED_TRACE(kosync);
    SetUp();
    queueSession();
    noteBook();
    server.stock = true;
    if (kosync) syncCredentials.serverType = KOReaderServerType::KOSYNC;

    const sleepSync::Result result = sleepNow();

    expectSteps(result, Status::SKIPPED, Status::DONE, Status::SKIPPED);
    EXPECT_EQ((*result.report)[StepId::STATS_UP].skip, Skip::UNSUPPORTED);
    EXPECT_EQ((*result.report)[StepId::STATS_DOWN].skip, Skip::UNSUPPORTED);
    EXPECT_EQ(result.report->outcome, Outcome::DONE);
    EXPECT_EQ(sent(PROGRESS_PUT), 1u);
    EXPECT_EQ(sent(SESSIONS), 0u);
  }
}

TEST_F(SleepSyncTest, WithoutANotedBookTheOtherStepsStillRun) {
  queueSession();

  const sleepSync::Result result = sleepNow();

  expectSteps(result, Status::DONE, Status::SKIPPED, Status::DONE);
  EXPECT_EQ((*result.report)[StepId::BOOK].skip, Skip::NO_BOOK);
  EXPECT_EQ(sent(SESSIONS), 1u);
  EXPECT_EQ(sent(PROGRESS_GET), 0u);
}

TEST_F(SleepSyncTest, ARunChangesNeitherTheDatedLogNorTheCounterId) {
  queueSession();
  sleepNow();  // makes the counter id
  queueSession(FLOOR - 4000);
  noteBook();
  const std::string log = fake::contents(LOG);
  const std::string id = fake::contents(UploadState::PATH).substr(4, 16);
  ASSERT_EQ(id.size(), 16u);

  stepAt = fake_arduino::ticks + 1000;
  expectSteps(sleepNow(), Status::DONE, Status::DONE, Status::DONE);

  EXPECT_EQ(sent(GLOBAL), 1u);
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH).substr(4, 16), id);
}

TEST_F(SleepSyncTest, HeldSessionsAreDatedOnceAndSentInTheSameRun) {
  struct Case {
    const char* name;
    bool logged, chip, stock;
  };
  const Case cases[] = {{"with a log", true, false, false},
                        {"empty log", false, false, false},
                        {"chip board, time set", false, true, false},
                        {"stock server, chip board", false, true, true}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    if (c.logged) queueSession();
    if (c.chip) {
      fake::chipPresent = true;
      fake::chipNow = TRUE_TIME;
      SETTINGS.clockHasBeenSynced = 1;
    }
    if (c.stock) {
      server.stock = true;
      syncCredentials.serverType = KOReaderServerType::KOSYNC;
      noteBook();
    }
    hold(FLOOR + 100);
    hold(FLOOR + 300);

    const sleepSync::Result result = sleepNow();

    ASSERT_TRUE(result.report.has_value());
    EXPECT_EQ((*result.report)[StepId::CLOCK].status, c.chip ? Status::SKIPPED : Status::DONE);
    if (c.chip) EXPECT_EQ((*result.report)[StepId::CLOCK].skip, Skip::TIME_SET);
    EXPECT_EQ(result.dated, 2u);
    EXPECT_EQ(heldSessions::count(), 0u);
    const std::vector<int64_t> starts = loggedStarts();
    ASSERT_EQ(starts.size(), c.logged ? 3u : 2u);
    EXPECT_GT(starts.back(), FLOOR + 1000000) << "dated by the step";
    if (c.stock) continue;
    EXPECT_EQ(sent(SESSIONS), 1u);
    for (const int64_t start : starts) {
      EXPECT_NE(bodyOf(SESSIONS).find("\"started_at\":" + std::to_string(start) + ","), std::string::npos) << start;
    }
    EXPECT_EQ(sent(GLOBAL), 1u);
  }
}

TEST_F(SleepSyncTest, WithoutNetworkTimeHeldSessionsStayUntilALaterRunHasIt) {
  queueSession();
  hold(FLOOR + 100);
  stepAt = NO_STEP;

  const sleepSync::Result first = sleepNow();

  ASSERT_TRUE(first.report.has_value());
  EXPECT_EQ(first.dated, 0u);
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_EQ(loggedStarts().size(), 1u);
  JsonDocument body;
  deserializeJson(body, bodyOf(SESSIONS));
  EXPECT_EQ(body["items"].size(), 1u);

  stepAt = fake_arduino::ticks + 1000;
  const sleepSync::Result later = sleepNow();

  EXPECT_EQ(later.dated, 1u);
  EXPECT_EQ(heldSessions::count(), 0u);
  ASSERT_EQ(loggedStarts().size(), 2u);
  EXPECT_NE(bodyOf(SESSIONS).find("\"started_at\":" + std::to_string(loggedStarts().back()) + ","), std::string::npos);
}

TEST_F(SleepSyncTest, PluginEventsOfDatedSessionsGoOutOnceWithinTheTimeLeft) {
  struct Case {
    const char* name;
    bool held, hooked;
    uint32_t drainMs, datingMs;
    size_t drains;
  };
  const Case cases[] = {{"nothing held", false, true, 60000, 0, 0},
                        {"nothing queued", true, false, 60000, 0, 0},
                        {"time left is the bound", true, true, 60000, 0, 1},
                        {"the caller's bound is lower", true, true, 2000, 0, 1},
                        {"no time left", true, true, 60000, LIMIT, 0}};
  static uint32_t datingMs = 0;
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    queueSession();
    if (c.held) hold(FLOOR + 100);
    datingMs = c.datingMs;
    if (c.hooked) {
      dating::setPublished([](const heldSessions::Held&, int64_t) { fake_arduino::ticks += datingMs; });
    }

    sleepNow(false, c.drainMs);

    ASSERT_EQ(drains.size(), c.drains);
    if (c.drains == 0) continue;
    const Drain& drain = drains.front();
    EXPECT_TRUE(drain.online);
    EXPECT_EQ(drain.maxAttempts, 4u);
    EXPECT_GT(drain.limits.maxElapsedMs, 0u);
    EXPECT_EQ(drain.requestsBefore, fakehttp::requests.size()) << "after the last step";
    EXPECT_EQ(drain.limits.maxElapsedMs, std::min<uint32_t>(c.drainMs, LIMIT - (drain.at - START)));
  }
}

TEST_F(SleepSyncTest, APluginHostThatDoesNotAnswerCostsNoStep) {
  queueSession();
  hold(FLOOR + 100);
  noteBook();
  dating::setPublished([](const heldSessions::Held&, int64_t) {});
  drainTakesMs = LIMIT;

  const sleepSync::Result result = sleepNow();

  EXPECT_EQ(drains.size(), 1u);
  EXPECT_EQ(result.dated, 1u);
  expectSteps(result, Status::DONE, Status::DONE, Status::DONE);
  EXPECT_EQ(result.report->outcome, Outcome::DONE);
  EXPECT_EQ(sent(PROGRESS_PUT), 1u);
}

}  // namespace
