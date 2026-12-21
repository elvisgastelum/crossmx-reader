// The book sync of the "Syncing device" page: what wakeSync::run sends, in which order, under which limits, and that
// Sync On Sleep and the manual pull keep their own order. WakeSync, SyncEngine, SyncOnSleep, SyncRequest,
// KOReaderSyncClient, ReadingSessionLog, StatsUploader, SplashRun and ClockSyncRun are real. The radio, the clock, the
// SD card, the HTTP client, the book, the renderer, the render lock and the heap are fakes; so are clippingSync,
// bookmarkSync, the document id, the progress mapper and the stats refresh, which each send or answer one thing.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Epub.h>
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
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Dating.h"
#include "SessionLogReader.h"
#include "WifiCredentialStore.h"
#include "activities/RenderLock.h"
#include "clippings/ClippingSync.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/power/SleepPolicy.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/sync/StatsPull.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"
#include "sync/BookmarkSync.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncEngine.h"
#include "sync/SyncRequest.h"
#include "sync/WakeSync.h"

namespace {
sleepPolicy::Board testBoard = sleepPolicy::Board::X4;
std::string documentId = "0123456789abcdef0123456789abcdef";  // what the fake document id answers
int statsRefreshes = 0;
std::vector<CrossPointPosition> mappedPositions;  // what the progress mapper was asked for
float localPercentage = 0.5f;                     // what it answers
const std::string BASE = "https://sync.test";
}  // namespace

// Link-level fakes. Each has the signature of the real function.
sleepPolicy::Board clockPolicy::board() { return testBoard; }

std::string KOReaderDocumentId::calculate(const std::string&) { return documentId; }
std::string KOReaderDocumentId::calculateFromFilename(const std::string&) { return documentId; }

SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition& pos) {
  mappedPositions.push_back(pos);
  return {"/body/DocFragment[1]/body/p[1]", localPercentage};
}

// The wake sync only uploads; a call here would be a bug.
StatsPull::State StatsPull::refresh(SyncRequest&) {
  ++statsRefreshes;
  return StatsPull::State::OK;
}

// One recognizable request each, through the request the engine gives them.
bool clippingSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/clippings", doc);
}
bool bookmarkSync::run(SyncRequest& sync, const std::string&, const std::string&) {
  JsonDocument doc;
  return sync.send(BASE + "/fake/bookmarks", doc);
}

namespace {

using wakeSync::Phase;
using wakeSync::Result;

constexpr unsigned long START = 100000;
constexpr int64_t FLOOR = 1760000000;  // the raw clock after a power-on with a restored floor
constexpr int64_t TRUE_TIME = 1780000000;
constexpr int64_t DELTA = TRUE_TIME - (FLOOR + 1000);  // the step: the raw clock reads FLOOR + 1000 before it
constexpr unsigned long NO_STEP = ~0UL;
constexpr uint32_t LIMIT = splashRun::LIMIT_MS;
const std::string BOOK = "/books/a.epub";
const std::string LOG = SessionLogReader::LOG_PATH;
const std::string SESSION_STATE = "/.crosspoint/reading_sessions_sync.json";

// What each request looks like in a trace.
std::string progressGet() { return "GET /syncs/progress/" + documentId + "?position_kinds=locator,percentage"; }
const std::string PROGRESS_PUT = "PUT /syncs/progress";
const std::string CLIPPINGS = "GET /fake/clippings";
std::string probeGet() { return "GET /api/v1/bookmarks/" + documentId + "?cursor=0&limit=1"; }
const std::string BOOKMARKS = "GET /fake/bookmarks";
const std::string SESSIONS = "PUT /api/v1/stats/sessions";
const std::string STATS_GLOBAL = "PUT /api/v1/stats/counters/global";
const std::string STATS_BOOKS = "PUT /api/v1/stats/counters/books";

// How the fake server answers; the hook below queues one response per request.
struct Server {
  int progressStatus = 200;  // < 0: no connection
  float remotePercentage = 0.25f;
  int clippingsStatus = 200;
  uint32_t delayMs = 0;  // every answer takes this long
};
Server server;

// What each request met, in order, plus a hook for something that happens at a request.
struct Seen {
  std::vector<bool> locked, lent, radioOn;
  std::function<void(const fakehttp::Request&)> extra;
};
Seen seen;

std::string pathOf(const std::string& url) { return url.rfind(BASE, 0) == 0 ? url.substr(BASE.size()) : url; }

// The ids of the sessions in a request body, as the server acknowledges them.
std::string acceptedIds(const std::string& body) {
  JsonDocument doc;
  deserializeJson(doc, body);
  JsonDocument answer;
  JsonArray ids = answer["accepted_session_ids"].to<JsonArray>();
  for (JsonVariantConst item : doc["items"].as<JsonArrayConst>()) ids.add(item["session_id"].as<std::string>());
  std::string out;
  serializeJson(answer, out);
  return out;
}

void answer(const fakehttp::Request& request) {
  seen.locked.push_back(fake_lock::held > 0);
  seen.lent.push_back(fake_gfx::lent());
  seen.radioOn.push_back(WiFi.getMode() == WIFI_STA);

  fakehttp::Response response;
  response.headerDelayMs = server.delayMs;
  response.body = "{}";
  const std::string path = pathOf(request.url);
  if (path.rfind("/syncs/progress/", 0) == 0) {
    response.status = server.progressStatus;
    char body[128];
    snprintf(body, sizeof(body), R"({"progress":"x","percentage":%.2f,"device":"d","device_id":"i","timestamp":5})",
             static_cast<double>(server.remotePercentage));
    response.body = server.progressStatus == 200 ? body : "";
  } else if (path == "/fake/clippings") {
    response.status = server.clippingsStatus;
  } else if (path.rfind("/api/v1/bookmarks/", 0) == 0) {
    response.body = R"({"sync_version":2})";
  } else if (path == "/api/v1/stats/sessions") {
    response.body = acceptedIds(request.body);
  } else if (path.rfind("/api/v1/stats/counters/", 0) == 0) {
    response.body = R"({"until": 1752345678, "counter_ids": 1})";
  }
  fakehttp::responses.push_back(response);
  if (seen.extra) seen.extra(request);
}

std::vector<std::string> trace() {
  std::vector<std::string> out;
  for (const auto& request : fakehttp::requests) out.push_back(request.method + " " + pathOf(request.url));
  return out;
}

bool has(const std::vector<std::string>& list, const std::string& what) {
  return std::find(list.begin(), list.end(), what) != list.end();
}

unsigned long stepAt = NO_STEP;  // the SNTP task answers when the fake clock reaches this tick
void sntpTask(const unsigned long ticks) {
  if (stepAt != NO_STEP && ticks >= stepAt) {
    stepAt = NO_STEP;
    const int64_t before = fake::rawTime;
    timeSource::beginStep();
    fake::now = TRUE_TIME;
    fake::rawTime = TRUE_TIME;
    timeSource::recordStep(before, TRUE_TIME);
  }
}

// A stop that is requested once the clock reaches `at`.
struct StopAt {
  unsigned long at = ~0UL;
};
bool stopWhenDue(void* context) {
  const auto* stop = static_cast<const StopAt*>(context);
  return stop->at != ~0UL && fake_arduino::ticks >= stop->at;
}

// What the caller of wakeSync::run sees: the phases, the state around each, and a stop it can raise.
struct Probe {
  std::vector<Phase> phases;
  std::vector<size_t> requestsBefore;  // requests sent when the phase was announced
  std::vector<bool> lockHeld, loanLent;
  bool stop = false;
};
bool stopRaised(void* context) { return static_cast<const Probe*>(context)->stop; }
void phaseAnnounced(void* context, const Phase phase) {
  auto* probe = static_cast<Probe*>(context);
  probe->phases.push_back(phase);
  probe->requestsBefore.push_back(fakehttp::requests.size());
  probe->lockHeld.push_back(fake_lock::held > 0);
  probe->loanLent.push_back(fake_gfx::lent());
}

Result runWake(Probe& probe, const unsigned long startedAt = START, const uint32_t limitMs = LIMIT) {
  GfxRenderer renderer;
  return wakeSync::run({.renderer = renderer,
                        .bookPath = BOOK,
                        .startedAt = static_cast<uint32_t>(startedAt),
                        .limitMs = limitMs,
                        .stop = stopRaised,
                        .onPhase = phaseAnnounced,
                        .context = &probe});
}

heldSessions::Held make(const int64_t raw, const uint32_t span) {
  heldSessions::Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = 0;
  held.rawEnd = raw + 60;
  held.seconds = 60;
  held.pages = 5;
  held.startBp = 10;
  held.endBp = 20;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book");
  snprintf(held.path, sizeof(held.path), "%s", BOOK.c_str());
  return held;
}

std::vector<int64_t> loggedStarts() {
  std::vector<int64_t> out;
  SessionLogReader reader;
  if (!reader.open(0)) return out;
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session.start);
  std::sort(out.begin(), out.end());
  return out;
}

// A dated session of 60 s, waiting in the log for an upload.
void queueSession(const int64_t start = FLOOR - 5000) {
  fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"0123456789abcdef0123456789abcdef\",\"start\":" +
                     std::to_string(start) + ",\"secs\":60,\"tz\":0,\"from\":0,\"to\":10,\"title\":\"Book\"}\n");
}

// The position the reader saved for the book.
void saveProgress(const std::vector<uint8_t>& bytes) {
  fake::add(fake_epub::cachePath + "/progress.bin", std::string(bytes.begin(), bytes.end()));
}

JsonDocument parse(const std::string& text) {
  JsonDocument doc;
  EXPECT_FALSE(deserializeJson(doc, text)) << text;
  return doc;
}

std::string bodyOf(const std::string& what) {
  for (const auto& request : fakehttp::requests) {
    if (request.method + " " + pathOf(request.url) == what) return request.body;
  }
  return {};
}

class WakeSyncTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake_wifi::reset();
    fake_store::saved.clear();
    fake_store::last.clear();
    fake_store::loads = 0;
    fake::reset();
    fake::resetCut();
    fake_nvs::storedSpan = 0;
    fake_nvs::clearKeyed();
    fake::keepsClock = true;
    fake::chipNow = 0;
    fake::now = FLOOR;
    fake::rawTime = FLOOR + 1000;
    testBoard = sleepPolicy::Board::X4;
    fake_battery::known = true;
    fake_battery::percent = 50;
    fake_gpio::usb = false;
    timeSource::detail::pending = timeSource::PendingRecord{};
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    manualClock::detail::reset();
    dating::setPublished(nullptr);
    splashRun::detail::rtc = splashRun::Record{};
    fake_arduino::ticks = START;
    fake_arduino::onDelay = sntpTask;
    fake_sntp::enabled = true;
    fake_sntp::restarts = 0;
    fake_sntp::onRestart = nullptr;
    fake::startSyncCalls = 0;
    stepAt = NO_STEP;

    fakehttp::reset();
    fakehttp::onRequest = answer;
    fakehttp::onTick = [] { ++fake_arduino::ticks; };  // a request's wait counts for millis() too
    server = Server{};
    seen = Seen{};
    syncCredentials = SyncCredentials{};
    fake_epub::reset();
    fake_heap::freeBytes = 200000;
    fake_heap::largestBlockBytes = 100000;
    fake_gfx::loansOpened = fake_gfx::loansClosed = 0;
    fake_lock::held = 0;
    fake_lock::taken = 0;
    documentId = "0123456789abcdef0123456789abcdef";
    mappedPositions.clear();
    localPercentage = 0.5f;
    statsRefreshes = 0;
    saveProgress({3, 0, 7, 0, 20, 0});
  }
  void TearDown() override {
    fake::keepsClock = false;
    fake_arduino::onDelay = nullptr;
    fakehttp::reset();
  }

  static void saveAndSee(const std::string& ssid) {
    fake_store::saved.push_back({ssid, "pw-" + ssid});
    fake_wifi::inRange.push_back({ssid, -50});
  }
  static bool radioOff() { return WiFi.getMode() == WIFI_MODE_NULL; }
  static void expectAll(const std::vector<bool>& flags, const bool value, const size_t count) {
    ASSERT_EQ(flags.size(), count);
    for (size_t i = 0; i < flags.size(); ++i) EXPECT_EQ(flags[i], value) << "request " << i;
  }
};

}  // namespace

TEST_F(WakeSyncTest, TheWholeSplashRunsNetworkTimeFirstThenTheProgressThenTheReadingDataWithTheRadioOnUntilTheEnd) {
  saveAndSee("A");
  fake_wifi::joinAfter["A"] = 500;
  stepAt = START + 4000;
  syncCredentials.syncClippings = true;
  queueSession(FLOOR - 5000);  // a session of an earlier day, already dated
  ASSERT_EQ(heldSessions::append(make(FLOOR + 100, timeSource::snapshot().span)), heldSessions::Added::ADDED);
  const int64_t corrected = FLOOR + 100 + DELTA;

  EXPECT_EQ(splashRun::sync(START, nullptr, nullptr, true), clockSyncRun::Result::SYNCED);
  EXPECT_TRUE(fakehttp::requests.empty()) << "the clock sync sends no book request";
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(loggedStarts(), (std::vector<int64_t>{FLOOR - 5000, corrected}));
  EXPECT_EQ(WiFi.getMode(), WIFI_STA) << "the radio stays on for the book sync";

  Probe probe;
  EXPECT_EQ(runWake(probe), Result::DONE);

  EXPECT_EQ(trace(), (std::vector<std::string>{progressGet(), PROGRESS_PUT, CLIPPINGS, probeGet(), BOOKMARKS, SESSIONS,
                                               STATS_GLOBAL, STATS_BOOKS}));
  const std::string sessions = bodyOf(SESSIONS);
  EXPECT_NE(sessions.find("\"started_at\":" + std::to_string(corrected) + ","), std::string::npos) << sessions;
  EXPECT_NE(sessions.find("\"started_at\":" + std::to_string(FLOOR - 5000) + ","), std::string::npos) << sessions;
  expectAll(seen.radioOn, true, fakehttp::requests.size());
  EXPECT_FALSE(fake_wifi::modemSleep) << "modem sleep is off for the requests";
  EXPECT_EQ(statsRefreshes, 0);
  EXPECT_EQ(WiFi.getMode(), WIFI_STA);

  clockSyncRun::radioOff();
  EXPECT_TRUE(radioOff());
}

TEST_F(WakeSyncTest, EachPhaseIsAnnouncedBeforeItsFirstRequestWithNoLockAndEveryRequestIsSentWithLockAndLoan) {
  syncCredentials.syncClippings = true;
  queueSession();
  Probe probe;

  EXPECT_EQ(runWake(probe), Result::DONE);

  EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
  EXPECT_EQ(probe.requestsBefore, (std::vector<size_t>{0, 2})) << "the progress GET and PUT come first";
  EXPECT_EQ(probe.lockHeld, (std::vector<bool>{false, false}));
  EXPECT_EQ(probe.loanLent, (std::vector<bool>{false, false}));
  ASSERT_GE(fakehttp::requests.size(), 8u);
  expectAll(seen.locked, true, fakehttp::requests.size());
  expectAll(seen.lent, true, fakehttp::requests.size());
  EXPECT_EQ(fake_lock::held, 0) << "the lock is free again";
  EXPECT_FALSE(fake_gfx::lent()) << "the loan is closed again";
}

TEST_F(WakeSyncTest, EveryRequestGetsAtMostFiveSecondsOrTheTimeLeftOfTheSharedLimit) {
  for (const auto& [spent, expected] : {std::pair<unsigned long, uint32_t>{0, 5000}, {17000, 3000}, {14000, 5000}}) {
    SCOPED_TRACE(spent);
    SetUp();
    syncCredentials.syncClippings = true;
    queueSession();
    Probe probe;

    EXPECT_EQ(runWake(probe, START - spent), Result::DONE);

    ASSERT_GE(fakehttp::requests.size(), 8u);
    for (const auto& request : fakehttp::requests) {
      EXPECT_EQ(request.timeoutMs, expected) << request.method << " " << request.url;
      EXPECT_TRUE(request.abortable) << request.method << " " << request.url;
    }
  }
}

TEST_F(WakeSyncTest, SlowRequestsSpendTheTwentySecondsThenNoNewRequestGoesOutAndTheSessionsStayQueued) {
  syncCredentials.syncClippings = true;
  queueSession();
  server.delayMs = 4000;
  Probe probe;

  EXPECT_EQ(runWake(probe), Result::DONE) << "a request that is not sent is only logged";

  EXPECT_EQ(trace(), (std::vector<std::string>{progressGet(), PROGRESS_PUT, CLIPPINGS, probeGet(), BOOKMARKS}));
  EXPECT_EQ(fake_arduino::ticks - START, 20000u);
  EXPECT_EQ(fake::files.count(SESSION_STATE), 0u) << "no session was acknowledged";

  // Later, with no limit: the same sessions go out through a fresh request.
  server.delayMs = 0;
  fakehttp::requests.clear();
  SyncRequest sync;
  EXPECT_TRUE(readingSessionLog::upload(sync));
  ASSERT_EQ(fakehttp::requests.size(), 1u);
  EXPECT_EQ(pathOf(fakehttp::requests[0].url), "/api/v1/stats/sessions");
  EXPECT_EQ(fakehttp::requests[0].timeoutMs, 0u) << "no time limit is left over";
  EXPECT_NE(fakehttp::requests[0].body.find("\"started_at\":" + std::to_string(FLOOR - 5000) + ","), std::string::npos);
  EXPECT_EQ(fake::files.count(SESSION_STATE), 1u);
}

TEST_F(WakeSyncTest, ALimitAlreadySpentSendsNothingAnnouncesNothingAndLeavesTheSessionsQueued) {
  queueSession();
  Probe probe;

  EXPECT_EQ(runWake(probe, START - LIMIT), Result::TIME_LIMIT);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_TRUE(probe.phases.empty());
  EXPECT_EQ(fake_lock::taken, 0);
  EXPECT_EQ(fake_gfx::loansOpened, 0);

  // Longer than the limit counts as spent too.
  EXPECT_EQ(runWake(probe, START - LIMIT - 5000), Result::TIME_LIMIT);
  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_TRUE(probe.phases.empty());
  EXPECT_EQ(fake::files.count(SESSION_STATE), 0u);

  SyncRequest sync;
  EXPECT_TRUE(readingSessionLog::upload(sync)) << "the session is still there for the next sync";
  EXPECT_EQ(trace(), (std::vector<std::string>{SESSIONS}));
}

TEST_F(WakeSyncTest, TheHeapFloorIs40000FreeAnd20000InTheLargestBlock) {
  struct Heap {
    size_t freeBytes, block;
    bool runs;
  };
  for (const Heap heap : {Heap{40000, 20000, true}, Heap{39999, 20000, false}, Heap{40000, 19999, false}}) {
    SCOPED_TRACE(std::to_string(heap.freeBytes) + "/" + std::to_string(heap.block));
    SetUp();
    queueSession();
    fake_heap::freeBytes = heap.freeBytes;
    fake_heap::largestBlockBytes = heap.block;
    Probe probe;

    const Result result = runWake(probe);

    if (heap.runs) {
      EXPECT_EQ(result, Result::DONE);
      EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
      EXPECT_FALSE(fakehttp::requests.empty());
    } else {
      EXPECT_EQ(result, Result::LOW_MEMORY);
      EXPECT_TRUE(fakehttp::requests.empty());
      EXPECT_TRUE(probe.phases.empty());
      EXPECT_EQ(fake::files.count(SESSION_STATE), 0u) << "the sessions stay queued";
      EXPECT_EQ(fake_epub::loadCalls, 0) << "the book is not even loaded";
    }
  }
}

// 37000 free passes the HTTP client's own floor of 35000, so only the wake sync's gate stops the run.
TEST_F(WakeSyncTest, MemoryThatDropsAfterTheBookWasLoadedEndsBeforeTheFirstRequest) {
  queueSession();
  fake_epub::onLoad = [] { fake_heap::freeBytes = 37000; };
  Probe probe;

  EXPECT_EQ(runWake(probe), Result::LOW_MEMORY);

  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS})) << "no reading data phase";
  EXPECT_EQ(fake_epub::loadCalls, 1);
  EXPECT_EQ(fake::files.count(SESSION_STATE), 0u);
  EXPECT_EQ(fake_lock::held, 0);
  EXPECT_FALSE(fake_gfx::lent());
}

TEST_F(WakeSyncTest, MemoryThatDropsDuringTheProgressPhaseEndsBeforeTheReadingData) {
  struct Drop {
    const char* name;
    size_t freeBytes, block;
    std::vector<std::string> sent;
  };
  // The HTTP client's floor is 35000 free and 20000 in a block: below it the PUT is not sent, above it only the gate
  // before the next phase notices.
  const Drop drops[] = {{"below the client floor", 200000, 10000, {progressGet()}},
                        {"above the client floor", 37000, 100000, {progressGet(), PROGRESS_PUT}}};
  for (const Drop& drop : drops) {
    SCOPED_TRACE(drop.name);
    SetUp();
    queueSession();
    seen.extra = [&drop](const fakehttp::Request&) {
      fake_heap::freeBytes = drop.freeBytes;
      fake_heap::largestBlockBytes = drop.block;
    };
    Probe probe;

    EXPECT_EQ(runWake(probe), Result::LOW_MEMORY);

    EXPECT_EQ(trace(), drop.sent);
    EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS}));
    EXPECT_EQ(fake::files.count(SESSION_STATE), 0u);
  }
}

TEST_F(WakeSyncTest, AnEpubWithAnAccountIsWantedWhateverSyncOnSleepSaysAndNothingElseIs) {
  for (const bool onSleep : {true, false}) {
    SCOPED_TRACE(onSleep);
    syncCredentials.syncOnSleep = onSleep;
    EXPECT_TRUE(wakeSync::wanted("/b/a.epub"));
    EXPECT_TRUE(wakeSync::wanted("/b/A.EPUB"));
  }

  for (const char* path : {"/b/a.xtc", "/b/a.xtch", "/b/a.txt", "/b/a.md", ""}) {
    SCOPED_TRACE(path);
    EXPECT_FALSE(wakeSync::wanted(path));
  }

  syncCredentials.credentials = false;
  EXPECT_FALSE(wakeSync::wanted("/b/a.epub"));
  EXPECT_FALSE(wakeSync::wanted("/b/A.EPUB"));
}

TEST_F(WakeSyncTest, TheServerFurtherAheadIsNeverMovedBackAndEveryOtherAnswerOnlyDecidesTheUpload) {
  struct Case {
    const char* name;
    int status;
    float remote;
    bool puts;
  };
  const Case cases[] = {
      {"server ahead", 200, 0.75f, false}, {"equal", 200, 0.5f, true},      {"server behind", 200, 0.25f, true},
      {"not found", 404, 0.0f, true},      {"no network", -1, 0.0f, false}, {"sign in failed", 401, 0.0f, false},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    syncCredentials.syncClippings = true;
    queueSession();
    server.progressStatus = c.status;
    server.remotePercentage = c.remote;
    Probe probe;

    EXPECT_EQ(runWake(probe), Result::DONE);

    const auto sent = trace();
    EXPECT_EQ(sent.front(), progressGet());
    EXPECT_EQ(has(sent, PROGRESS_PUT), c.puts);
    EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}))
        << "the reading data still runs";
    EXPECT_TRUE(has(sent, CLIPPINGS));
    EXPECT_TRUE(has(sent, SESSIONS));
    if (c.puts) {
      const JsonDocument put = parse(bodyOf(PROGRESS_PUT));
      EXPECT_EQ(put["document"].as<std::string>(), documentId);
      EXPECT_EQ(put["percentage"].as<float>(), 0.5f) << "the local position";
      EXPECT_EQ(put["progress"].as<std::string>(), "/body/DocFragment[1]/body/p[1]");
    }
  }
}

TEST_F(WakeSyncTest, TheSavedPositionOfFourSixAndTenBytesReachesTheMapperAsTheReaderWroteIt) {
  fake_epub::spineCount = 5000;
  struct Case {
    const char* name;
    std::vector<uint8_t> bytes;
    int spine, page, total;
    uint32_t offset;
    bool hasOffset;
  };
  const Case cases[] = {
      {"4 bytes", {0x02, 0x01, 0x04, 0x03}, 0x0102, 0x0304, 0, 0, false},
      {"6 bytes", {0x02, 0x01, 0x04, 0x03, 0x06, 0x05}, 0x0102, 0x0304, 0x0506, 0, false},
      {"10 bytes",
       {0x02, 0x01, 0x04, 0x03, 0x06, 0x05, 0x0D, 0x0C, 0x0B, 0x0A},
       0x0102,
       0x0304,
       0x0506,
       0x0A0B0C0D,
       true},
      {"the last-page sentinel", {0x02, 0x01, 0xFF, 0xFF, 0x06, 0x05}, 0x0102, 0, 0x0506, 0, false},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    fake_epub::spineCount = 5000;
    saveProgress(c.bytes);
    Probe probe;

    EXPECT_EQ(runWake(probe), Result::DONE);

    ASSERT_EQ(mappedPositions.size(), 1u);
    const CrossPointPosition& position = mappedPositions[0];
    EXPECT_EQ(position.spineIndex, c.spine);
    EXPECT_EQ(position.pageNumber, c.page);
    EXPECT_EQ(position.totalPages, c.total);
    EXPECT_EQ(position.visibleTextOffset, c.offset);
    EXPECT_EQ(position.hasVisibleTextOffset, c.hasOffset);
    EXPECT_TRUE(position.hasResolvedSpineIndex);
    EXPECT_TRUE(position.hasMappedPage);
    EXPECT_EQ(trace().front(), progressGet());
  }
}

TEST_F(WakeSyncTest, ASpineIndexAtTheSpineCountIsTheFinishedBookAtTheLastChapter) {
  fake_epub::spineCount = 10;
  for (const uint8_t spine : {10, 11}) {
    SCOPED_TRACE(static_cast<int>(spine));
    SetUp();
    saveProgress({spine, 0, 7, 0, 20, 0, 1, 0, 0, 0});
    Probe probe;

    EXPECT_EQ(runWake(probe), Result::DONE);

    ASSERT_EQ(mappedPositions.size(), 1u);
    const CrossPointPosition& position = mappedPositions[0];
    EXPECT_EQ(position.spineIndex, 9);
    EXPECT_EQ(position.pageNumber, 1);
    EXPECT_EQ(position.totalPages, 2);
    EXPECT_EQ(position.visibleTextOffset, 0u);
    EXPECT_FALSE(position.hasVisibleTextOffset);
    EXPECT_TRUE(position.hasResolvedSpineIndex);
    EXPECT_FALSE(position.hasMappedPage);
  }
}

TEST_F(WakeSyncTest, NoUsablePositionOrNoBookSendsNoProgressRequestAndTheReadingDataStillRuns) {
  struct Case {
    const char* name;
    std::function<void()> arrange;
  };
  const Case cases[] = {
      {"no file", [] { fake::files.erase(fake_epub::cachePath + "/progress.bin"); }},
      {"empty file", [] { saveProgress({}); }},
      {"5 bytes", [] { saveProgress({1, 0, 2, 0, 3}); }},
      {"3 bytes", [] { saveProgress({1, 0, 2}); }},
      {"book does not load", [] { fake_epub::loads = false; }},
      {"book without chapters", [] { fake_epub::spineCount = 0; }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    syncCredentials.syncClippings = true;
    queueSession();
    c.arrange();
    Probe probe;

    EXPECT_EQ(runWake(probe), Result::DONE);

    const auto sent = trace();
    EXPECT_EQ(sent, (std::vector<std::string>{CLIPPINGS, probeGet(), BOOKMARKS, SESSIONS, STATS_GLOBAL, STATS_BOOKS}));
    EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
    EXPECT_TRUE(mappedPositions.empty());
  }
}

TEST_F(WakeSyncTest, AStopBeforeTheFirstPhaseSendsNothing) {
  queueSession();
  Probe probe;
  probe.stop = true;

  EXPECT_EQ(runWake(probe), Result::STOPPED);

  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_TRUE(probe.phases.empty());
  EXPECT_EQ(fake_epub::loadCalls, 0);
  EXPECT_EQ(fake::files.count(SESSION_STATE), 0u);
}

TEST_F(WakeSyncTest, AStopDuringTheProgressPhaseEndsBeforeTheReadingData) {
  queueSession();
  Probe probe;
  seen.extra = [&probe](const fakehttp::Request&) { probe.stop = true; };

  EXPECT_EQ(runWake(probe), Result::STOPPED);

  EXPECT_EQ(trace(), (std::vector<std::string>{progressGet(), PROGRESS_PUT})) << "the phase in progress is finished";
  EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS}));
  EXPECT_EQ(fake::files.count(SESSION_STATE), 0u);
  EXPECT_EQ(fake_lock::held, 0);
  EXPECT_FALSE(fake_gfx::lent());
}

TEST_F(WakeSyncTest, WithNoDocumentIdNothingIsSent) {
  queueSession();
  documentId.clear();
  Probe probe;

  EXPECT_EQ(runWake(probe), Result::NO_DOCUMENT);

  EXPECT_TRUE(fakehttp::requests.empty());
  EXPECT_TRUE(probe.phases.empty());
  EXPECT_EQ(fake_epub::loadCalls, 0);
}

TEST_F(WakeSyncTest, SyncOnSleepKeepsItsOrderWithTheExtensionsFirstThenTheProgressAndNoTimeLimit) {
  syncCredentials.syncClippings = true;
  queueSession();
  syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
  ASSERT_TRUE(syncEngine::prepareSleepSync());

  syncEngine::syncOnSleep();

  EXPECT_EQ(trace(), (std::vector<std::string>{CLIPPINGS, probeGet(), BOOKMARKS, SESSIONS, STATS_GLOBAL, STATS_BOOKS,
                                               progressGet(), PROGRESS_PUT}));
  for (const auto& request : fakehttp::requests) {
    EXPECT_EQ(request.timeoutMs, 0u) << "no SyncDeadline: " << request.url;
    EXPECT_FALSE(request.abortable) << request.url;
  }
  const JsonDocument put = parse(bodyOf(PROGRESS_PUT));
  EXPECT_EQ(put["document"].as<std::string>(), documentId);
  EXPECT_EQ(put["percentage"].as<float>(), 0.5f);
  EXPECT_FALSE(syncEngine::sleepSyncPending());
}

TEST_F(WakeSyncTest, SyncOnSleepDoesNotMoveTheServerBackwards) {
  server.remotePercentage = 0.75f;
  queueSession();
  syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
  ASSERT_TRUE(syncEngine::prepareSleepSync());

  syncEngine::syncOnSleep();

  EXPECT_EQ(trace(),
            (std::vector<std::string>{probeGet(), BOOKMARKS, SESSIONS, STATS_GLOBAL, STATS_BOOKS, progressGet()}));
}

TEST_F(WakeSyncTest, APullSyncsTheExtensionsBeforeTheProgressGet) {
  syncCredentials.syncClippings = true;
  queueSession();

  const syncEngine::Pull pull = syncEngine::pull(BOOK, false);

  EXPECT_EQ(trace(), (std::vector<std::string>{CLIPPINGS, probeGet(), BOOKMARKS, SESSIONS, STATS_GLOBAL, STATS_BOOKS,
                                               progressGet()}));
  EXPECT_EQ(pull.documentHash, documentId);
  EXPECT_TRUE(pull.extensionsSynced);
  EXPECT_EQ(pull.result, KOReaderSyncClient::OK);
  EXPECT_EQ(pull.remote.percentage, 0.25f);
  for (const auto& request : fakehttp::requests) EXPECT_EQ(request.timeoutMs, 0u) << request.url;
}

TEST_F(WakeSyncTest, WhenClippingsAreOnAndFailSyncOnSleepAsksForNoProgress) {
  syncCredentials.syncClippings = true;
  server.clippingsStatus = 500;
  queueSession();
  syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
  ASSERT_TRUE(syncEngine::prepareSleepSync());

  syncEngine::syncOnSleep();

  EXPECT_EQ(trace(), (std::vector<std::string>{CLIPPINGS, probeGet(), BOOKMARKS, SESSIONS, STATS_GLOBAL, STATS_BOOKS}))
      << "the other extensions still go; the progress does not";
}

TEST_F(WakeSyncTest, TheClockSyncKeepsTheRadioOnlyAfterSyncedAndOnlyWhenAskedTo) {
  struct Case {
    const char* name;
    clockSyncRun::Result expected;
    std::function<void(StopAt&)> arrange;
  };
  const Case ended[] = {
      {"no network", clockSyncRun::Result::NO_NETWORK, [](StopAt&) {}},
      {"join failed", clockSyncRun::Result::JOIN_FAILED, [](StopAt&) { saveAndSee("A"); }},
      {"no time", clockSyncRun::Result::NO_TIME,
       [](StopAt&) {
         saveAndSee("A");
         fake_wifi::joinAfter["A"] = 300;
       }},
      {"stopped", clockSyncRun::Result::STOPPED,
       [](StopAt& stop) {
         saveAndSee("A");
         fake_wifi::joinAfter["A"] = 300;
         stop.at = START + 200;
       }},
  };
  for (const bool keepRadio : {true, false}) {
    for (const Case& c : ended) {
      SCOPED_TRACE(std::string(c.name) + (keepRadio ? " keepRadio" : ""));
      SetUp();
      StopAt stop;
      c.arrange(stop);

      EXPECT_EQ(clockSyncRun::run({.logTag = "CLK",
                                   .limitMs = 0,
                                   .timeWaitMs = 5000,
                                   .stop = stopWhenDue,
                                   .stopContext = &stop,
                                   .keepRadio = keepRadio}),
                c.expected);

      EXPECT_TRUE(radioOff());
    }
  }

  for (const bool keepRadio : {true, false}) {
    SCOPED_TRACE(keepRadio);
    SetUp();
    saveAndSee("A");
    fake_wifi::joinAfter["A"] = 500;
    stepAt = START + 4000;
    StopAt stop;

    EXPECT_EQ(clockSyncRun::run({.logTag = "CLK",
                                 .limitMs = 0,
                                 .timeWaitMs = 5000,
                                 .stop = stopWhenDue,
                                 .stopContext = &stop,
                                 .keepRadio = keepRadio}),
              clockSyncRun::Result::SYNCED);

    EXPECT_EQ(radioOff(), !keepRadio);
    if (keepRadio) {
      EXPECT_EQ(WiFi.getMode(), WIFI_STA);
      clockSyncRun::radioOff();
      EXPECT_TRUE(radioOff());
    }
  }
}
