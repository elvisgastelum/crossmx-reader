// The sync of a timer wake, called as ClockSleep.cpp calls it, against a scripted server, built as for the X4 (an
// ESP32-C3): the statistics steps lock a renderer that was not started, and the requests use a heap block. The radio,
// the clock, SNTP, the SD card, the HTTP client and the book are fakes; so are clippingSync, bookmarkSync, the document
// id, the progress mapper, the time zone and the plugin events.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <BuildScratch.h>
#include <CrossPointSettings.h>
#include <CrossPointState.h>
#include <Epub.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalMemory.h>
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
#include <map>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#include "Dating.h"
#include "SessionLogReader.h"
#include "WifiCredentialStore.h"
#include "activities/RenderLock.h"
#include "clippings/ClippingSync.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/sync/PendingPosition.h"
#include "readingstats/sync/SilentWakeSync.h"
#include "readingstats/sync/UploadState.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "sync/BookmarkSync.h"
#include "sync/SyncRequest.h"
#include "sync/WakeSync.h"
#include "util/PluginEvents.h"
#include "util/Timezones.h"

namespace {
constexpr uint32_t LIMIT = 28000;
constexpr unsigned long NO_STEP = ~0UL;
constexpr int64_t FLOOR = 1760000000;  // the raw clock after a power-on with a restored floor
constexpr int64_t TRUE_TIME = 1780000000;
const std::string DOC = "0123456789abcdef0123456789abcdef";
const std::string BOOK = "/books/a.epub";
const std::string BASE = "https://sync.test";
const std::string LOG = SessionLogReader::LOG_PATH;

std::vector<std::string> hashedPaths;  // the books a document id was asked for
std::vector<std::string> pluginCalls;  // "refresh" and "emit <start_time>", in order
int zoneApplied = 0;
bool failRequestBlock = false;  // the heap has no block for the requests
}  // namespace

// Fails only the one allocation of SilentWakeSync, and only when a test asks for it.
void* operator new[](const std::size_t size, const std::nothrow_t&) noexcept {
  if (failRequestBlock && size == SyncRequest::BUFFER_SIZE) return nullptr;
  return ::operator new(size, std::nothrow);
}

// Link-level fakes. Each has the signature of the real function.
sleepPolicy::Board clockPolicy::board() { return sleepPolicy::Board::X4; }
std::string KOReaderDocumentId::calculate(const std::string& path) {
  hashedPaths.push_back(path);
  return DOC;
}
std::string KOReaderDocumentId::calculateFromFilename(const std::string& path) {
  hashedPaths.push_back(path);
  return DOC;
}
SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition&) {
  return {"/body/DocFragment[1]/body/p[1]", 0.5f};
}
CrossPointPosition ProgressMapper::toCrossPoint(const std::shared_ptr<Epub>&, const SavedProgressPosition&,
                                                GfxRenderer&, int, int, int) {
  CrossPointPosition position{5, 3, 12};
  position.hasResolvedSpineIndex = true;
  position.hasMappedPage = true;
  return position;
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
void timezones::applyToClock() { ++zoneApplied; }
void pluginevents::refreshSubscriptions() { pluginCalls.push_back("refresh"); }
// As the real table: nobody is subscribed before it was read.
bool pluginevents::anySubscriber(Event) {
  return std::find(pluginCalls.begin(), pluginCalls.end(), "refresh") != pluginCalls.end();
}
void pluginevents::emit(Event, const Var* vars, const size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (std::string(vars[i].key) == "start_time") pluginCalls.push_back(std::string("emit ") + vars[i].value);
  }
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

struct Server {
  uint32_t delayMs = 0;  // how long every /api/ answer takes
  float remotePercentage = 0.25f;
} server;
std::vector<unsigned long> sentAt;  // the tick at which each request started
bool pressed = false;               // the power button
std::string pressAt;                // the request during which it is pressed

std::string pathOf(const std::string& url) {
  const std::string path = url.rfind(BASE, 0) == 0 ? url.substr(BASE.size()) : url;
  return path.substr(0, path.find('?'));
}

fakehttp::Response respond(const fakehttp::Request& request) {
  const std::string path = pathOf(request.url);
  if (path.rfind("/syncs/progress/", 0) == 0) {
    return {200, R"({"progress":"x","percentage":)" + std::to_string(server.remotePercentage) +
                     R"(,"device":"d","device_id":"i","timestamp":5})"};
  }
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
  if (path.rfind("/api/", 0) == 0) response.headerDelayMs = server.delayMs;
  if (request.method + " " + path == pressAt) {
    pressed = true;
    response.headerDelayMs = 2000;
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
const std::string DOWN_PREFIX = "GET /api/v1/stats/";

unsigned long stepAt = NO_STEP;  // SNTP answers when the fake clock reaches this tick
size_t requestsAtTime = 0;       // requests sent before it did
void sntpTask(const unsigned long ticks) {
  if (stepAt == NO_STEP || ticks < stepAt) return;
  stepAt = NO_STEP;
  requestsAtTime = fakehttp::requests.size();
  const int64_t before = fake::rawTime;
  timeSource::beginStep();
  fake::now = TRUE_TIME + 5000;  // the trusted floor can sit ahead of the system clock
  fake::rawTime = TRUE_TIME;
  timeSource::recordStep(before, TRUE_TIME);
}

void queueSession(const int64_t start = FLOOR - 5000) {
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + DOC + "\",\"start\":" + std::to_string(start) +
                     ",\"secs\":60,\"tz\":0,\"from\":0,\"to\":10,\"title\":\"Book\"}\n");
}

// A session read before the device knew the time, with the document hash a plugin event needs.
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
  heldSessions::docFromHex(DOC.c_str(), held.pluginDoc);
  held.hasPluginDoc = true;
  snprintf(held.title, sizeof(held.title), "Book");
  snprintf(held.path, sizeof(held.path), "%s", BOOK.c_str());
  ASSERT_EQ(heldSessions::append(held), heldSessions::Added::ADDED);
}

int64_t lastLoggedStart() {
  int64_t start = 0;
  SessionLogReader reader;
  if (!reader.open(0)) return start;
  SessionLogReader::Session session;
  while (reader.next(session)) start = session.start;
  return start;
}

std::map<std::string, std::string> card() {
  std::map<std::string, std::string> out;
  for (const auto& [path, node] : fake::files) out[path] = fake::contents(path);
  return out;
}

std::string progressBin() { return fake::contents(fake_epub::cachePath + "/progress.bin"); }

bool stopWhenPressed(void*) { return pressed; }

// What a timer wake finds: nothing loaded, no framebuffer. `at` is millis() when the sync starts.
std::optional<syncProcess::Report> wake(const unsigned long at = 500) {
  fakehttp::requests.clear();
  sentAt.clear();
  pluginCalls.clear();
  APP_STATE = CrossPointState{};
  dating::setPublished(nullptr);
  fake_arduino::ticks = at;
  stepAt = at + 3000;  // after the scan and the join
  GfxRenderer renderer;
  const auto report = silentWakeSync::run(renderer, stopWhenPressed, nullptr);
  EXPECT_EQ(fake_gfx::begins, 0);
  EXPECT_EQ(fake_gfx::loansOpened, 0);
  EXPECT_EQ(fake_lock::held, 0);
  EXPECT_EQ(buildscratch::claim(1), nullptr) << "nothing stays lent";
  EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL);
  return report;
}

void expectSteps(const std::optional<syncProcess::Report>& report, const Status clock, const Status up,
                 const Status book, const Status down) {
  ASSERT_TRUE(report.has_value());
  EXPECT_EQ((*report)[StepId::CLOCK].status, clock);
  EXPECT_EQ((*report)[StepId::STATS_UP].status, up);
  EXPECT_EQ((*report)[StepId::BOOK].status, book);
  EXPECT_EQ((*report)[StepId::STATS_DOWN].status, down);
}

class SilentWakeSyncTest : public ::testing::Test {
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
    timeSource::detail::pending = timeSource::PendingRecord{};
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    manualClock::detail::reset();
    fake_arduino::ticks = 0;
    fake_arduino::onDelay = sntpTask;
    fake_sntp::enabled = true;
    fake_sntp::onRestart = nullptr;
    requestsAtTime = 0;
    fakehttp::reset();
    fakehttp::onRequest = answer;
    fakehttp::onTick = [] { ++fake_arduino::ticks; };
    server = Server{};
    syncCredentials = SyncCredentials{};
    pressed = false;
    pressAt.clear();
    hashedPaths.clear();
    zoneApplied = 0;
    failRequestBlock = false;
    fake_heap::freeBytes = 200000;
    fake_heap::largestBlockBytes = 100000;
    fake_lock::held = 0;
    fake_lock::taken = 0;
    fake_gfx::begins = fake_gfx::loansMade = fake_gfx::loansOpened = fake_gfx::loansClosed = 0;
    fake_epub::reset();
    fake::add(fake_epub::cachePath + "/progress.bin", std::string("\3\0\7\0\x14\0", 6));
    fake::add(CrossPointState::getFilePath(), "{\"openEpubPath\":\"" + BOOK + "\"}");
  }
  void TearDown() override {
    dating::setPublished(nullptr);
    fake_arduino::onDelay = nullptr;
    fakehttp::reset();
  }
};

TEST_F(SilentWakeSyncTest, ItAsksForTheTimeThenSendsStatisticsThenAsksForTheBookThenFetchesStatistics) {
  queueSession();

  const auto report = wake();

  expectSteps(report, Status::DONE, Status::DONE, Status::DONE, Status::DONE);
  EXPECT_EQ(report->outcome, Outcome::DONE);
  EXPECT_EQ(stepAt, NO_STEP);
  EXPECT_EQ(requestsAtTime, 0u) << "network time before the first request";
  const Trace first{PROBE, SESSIONS, GLOBAL, BOOKS, PROGRESS_GET};
  const Trace all = trace();
  ASSERT_GT(all.size(), first.size());
  EXPECT_EQ(Trace(all.begin(), all.begin() + first.size()), first);
  for (size_t i = first.size(); i < all.size(); ++i) EXPECT_EQ(all[i].rfind(DOWN_PREFIX, 0), 0u) << all[i];
  EXPECT_EQ(sent(PROGRESS_GET), 1u);
  EXPECT_EQ(sent(PROGRESS_PUT), 0u);
  EXPECT_EQ(APP_STATE.openEpubPath, BOOK);
  ASSERT_FALSE(hashedPaths.empty());
  for (const std::string& path : hashedPaths) EXPECT_EQ(path, BOOK);
  EXPECT_EQ(SETTINGS.loads, 1);
  EXPECT_EQ(zoneApplied, 1);
}

TEST_F(SilentWakeSyncTest, WithoutADisplayNoFramebufferIsLentAndNoPageChanges) {
  queueSession();
  server.remotePercentage = 0.75f;
  const std::string page = progressBin();

  expectSteps(wake(), Status::DONE, Status::DONE, Status::DONE, Status::DONE);

  EXPECT_EQ(fake_gfx::loansMade, 2) << "one for each statistics step, both inert";
  EXPECT_EQ(fake_lock::taken, 2);
  EXPECT_EQ(progressBin(), page);
}

TEST_F(SilentWakeSyncTest, EveryWakeAsksForTheTimeAlsoWhenTheClockWasSyncedBefore) {
  for (int run = 0; run < 2; ++run) {
    SCOPED_TRACE(run);
    requestsAtTime = 1;
    const auto report = wake();
    ASSERT_TRUE(report.has_value());
    EXPECT_EQ((*report)[StepId::CLOCK].status, Status::DONE);
    EXPECT_EQ(stepAt, NO_STEP) << "network time arrived in this run";
    EXPECT_EQ(requestsAtTime, 0u);
  }
}

TEST_F(SilentWakeSyncTest, NothingStartsAfterTwentyEightSecondsCountedFromTheWake) {
  for (const unsigned long at : {0UL, 1200UL}) {
    SCOPED_TRACE(at);
    SetUp();
    queueSession();
    fake_wifi::joinAfter["A"] = 9000;
    server.delayMs = 4900;
    fakehttp::requests.clear();
    sentAt.clear();
    fake_arduino::ticks = at;
    stepAt = 13800;
    GfxRenderer renderer;

    // Not wake(): the time of the step is fixed here, whenever the sync starts.
    const auto report = silentWakeSync::run(renderer, stopWhenPressed, nullptr);

    expectSteps(report, Status::DONE, Status::UNFINISHED, Status::UNFINISHED, Status::UNFINISHED);
    EXPECT_EQ(report->outcome, Outcome::UNFINISHED);
    ASSERT_FALSE(sentAt.empty());
    for (const unsigned long sentTick : sentAt) EXPECT_LT(sentTick, LIMIT);
    EXPECT_EQ(sent(BOOKS), 0u) << "it would start at 28500";
    EXPECT_EQ(sent(PROGRESS_GET), 0u);
    EXPECT_LT(fake_arduino::ticks, LIMIT + 100) << "the running request is cut at the limit";
    EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL);
  }
}

TEST_F(SilentWakeSyncTest, WithAutomaticSyncOffOrUnreadableNothingIsLoadedOrSent) {
  for (const bool unreadable : {false, true}) {
    SCOPED_TRACE(unreadable);
    SetUp();
    fake::add(KOReaderCredentialStore::getFilePath(), "{}");
    syncCredentials.syncOnSleep = unreadable;
    syncCredentials.readable = !unreadable;
    queueSession();
    hold(FLOOR + 100);
    const auto before = card();

    const auto report = wake();

    EXPECT_FALSE(report.has_value());
    EXPECT_EQ(fake_wifi::touches, 0);
    EXPECT_TRUE(fakehttp::requests.empty());
    EXPECT_EQ(SETTINGS.loads, 0);
    EXPECT_EQ(APP_STATE.loads, 0);
    EXPECT_EQ(zoneApplied, 0);
    EXPECT_TRUE(pluginCalls.empty());
    EXPECT_EQ(card(), before);
  }
}

TEST_F(SilentWakeSyncTest, AFurtherServerPositionIsKeptAndAskedAboutAtTheNextUserWake) {
  syncCredentials.syncBehavior = KOReaderSyncBehavior::ASK_EVERY_TIME;
  server.remotePercentage = 0.75f;
  const std::string page = progressBin();

  const auto report = wake();

  ASSERT_TRUE(report.has_value());
  EXPECT_EQ((*report)[StepId::BOOK].status, Status::DONE);
  EXPECT_EQ(progressBin(), page);
  pendingPosition::RemotePosition kept;
  ASSERT_TRUE(pendingPosition::loadRemote(DOC, kept));
  EXPECT_FLOAT_EQ(kept.percentage, 0.75f);

  fakehttp::requests.clear();
  GfxRenderer renderer;
  renderer.begin();
  wakeSync::Continuation continuation;
  EXPECT_TRUE(wakeSync::applyKept(renderer, BOOK, true, continuation));

  EXPECT_EQ(continuation.kind, wakeSync::Continuation::Kind::ASK);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_EQ(progressBin(), page);
}

TEST_F(SilentWakeSyncTest, WithNothingHeldTheDatedLogAndTheCounterIdAreNotRewritten) {
  queueSession();
  wake();  // makes the counter id
  const std::string id = fake::contents(UploadState::PATH).substr(4, 16);
  ASSERT_EQ(id.size(), 16u);
  queueSession(FLOOR - 4000);
  const std::string log = fake::contents(LOG);

  expectSteps(wake(), Status::DONE, Status::DONE, Status::DONE, Status::DONE);

  EXPECT_EQ(sent(SESSIONS), 1u);
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH).substr(4, 16), id);

  const std::string state = fake::contents(UploadState::PATH);
  expectSteps(wake(), Status::DONE, Status::DONE, Status::DONE, Status::DONE);
  EXPECT_EQ(fake::contents(LOG), log);
  EXPECT_EQ(fake::contents(UploadState::PATH), state) << "nothing new to send";
}

TEST_F(SilentWakeSyncTest, AHeldSessionIsDatedSentAndAnnouncedInTheSameRun) {
  hold(FLOOR + 100);

  const auto report = wake();

  ASSERT_TRUE(report.has_value());
  EXPECT_EQ(heldSessions::count(), 0u);
  const std::string start = std::to_string(lastLoggedStart());
  EXPECT_GT(lastLoggedStart(), FLOOR + 1000000) << "dated by the step";
  EXPECT_NE(bodyOf(SESSIONS).find("\"started_at\":" + start + ","), std::string::npos) << bodyOf(SESSIONS);
  EXPECT_EQ(pluginCalls, (Trace{"refresh", "emit " + start}));
}

TEST_F(SilentWakeSyncTest, WithNothingHeldTheSubscriptionsAreNotRead) {
  queueSession();
  wake();
  EXPECT_TRUE(pluginCalls.empty());
}

TEST_F(SilentWakeSyncTest, APowerPressDuringARequestEndsTheRun) {
  queueSession();
  pressAt = SESSIONS;

  const auto report = wake();

  ASSERT_TRUE(report.has_value());
  EXPECT_EQ(report->outcome, Outcome::STOPPED);
  EXPECT_EQ(trace(), (Trace{PROBE, SESSIONS}));
  EXPECT_EQ((*report)[StepId::BOOK].status, Status::UNFINISHED);
  EXPECT_EQ((*report)[StepId::STATS_DOWN].status, Status::UNFINISHED);
}

TEST_F(SilentWakeSyncTest, APowerPressWhileTheBookIsAskedForCutsThatRequest) {
  pressAt = PROGRESS_GET;

  const auto report = wake();

  ASSERT_TRUE(report.has_value());
  EXPECT_EQ(report->outcome, Outcome::STOPPED);
  EXPECT_EQ((*report)[StepId::BOOK].status, Status::UNFINISHED);
  EXPECT_EQ((*report)[StepId::STATS_DOWN].status, Status::UNFINISHED);
  EXPECT_EQ(trace().back(), PROGRESS_GET);
  EXPECT_LT(fake_arduino::ticks, sentAt.back() + 200) << "the answer would take 2000";
  pendingPosition::RemotePosition kept;
  EXPECT_FALSE(pendingPosition::loadRemote(DOC, kept));
}

TEST_F(SilentWakeSyncTest, WithoutMemoryForTheRequestsOnlyTheStatisticsAreSkipped) {
  queueSession();
  failRequestBlock = true;

  const auto report = wake();

  expectSteps(report, Status::DONE, Status::SKIPPED, Status::DONE, Status::SKIPPED);
  EXPECT_EQ((*report)[StepId::STATS_UP].skip, Skip::NO_RENDERER);
  EXPECT_EQ((*report)[StepId::STATS_DOWN].skip, Skip::NO_RENDERER);
  EXPECT_EQ(trace(), (Trace{PROGRESS_GET}));
}

TEST_F(SilentWakeSyncTest, TheSessionUploadCarriesTheSystemTimeAfterTheStep) {
  queueSession();

  wake();

  JsonDocument body;
  deserializeJson(body, bodyOf(SESSIONS));
  EXPECT_EQ(body["device_time"].as<int64_t>(), TRUE_TIME) << bodyOf(SESSIONS);
}

}  // namespace
