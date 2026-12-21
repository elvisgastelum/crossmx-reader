// The book sync of the "Syncing device" page: what wakeSync::run sends, in which order, under which limits, and that
// Sync On Sleep and the manual pull keep their own order. WakeSync, SyncEngine, SyncOnSleep, SyncRequest,
// KOReaderSyncClient, ReadingSessionLog, StatsUploader, SplashRun and ClockSyncRun are real. The radio, the clock, the
// SD card, the HTTP client, the book, the renderer, the render lock and the heap are fakes; so are clippingSync,
// bookmarkSync, the document id, the progress mapper and the stats refresh, which each send or answer one thing.
// The mapper answers the position that a test sets for the server's record, so a comparison needs no book.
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
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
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
#include "readingstats/sync/SeenRecords.h"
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
#include "sync/WakeDecision.h"
#include "sync/WakeSync.h"

namespace {
sleepPolicy::Board testBoard = sleepPolicy::Board::X4;
std::string documentId = "0123456789abcdef0123456789abcdef";  // what the fake document id answers
std::string binaryId;                                         // what the binary document id answers; empty: documentId
int statsRefreshes = 0;
std::vector<CrossPointPosition> mappedPositions;  // what the progress mapper was asked for
float localPercentage = 0.5f;                     // what it answers
const std::string BASE = "https://sync.test";

// The position that the fake progress mapper gives a server record. Unresolved: no spine or page, so the comparison
// falls back to the percentages.
struct Mapped {
  bool resolved = false;
  int spine = 0, page = 0, total = 12;
  bool hasOffset = false;
  uint32_t offset = 0;
};
Mapped remoteMapped;                          // for every XPath not in mappedByXPath
std::map<std::string, Mapped> mappedByXPath;  // by the XPath of the record
int comparisons = 0;                          // records mapped for a comparison
std::vector<bool> mapLocked, mapLent;         // the render lock and the loan at each mapping
}  // namespace

// Link-level fakes. Each has the signature of the real function.
sleepPolicy::Board clockPolicy::board() { return testBoard; }

std::string KOReaderDocumentId::calculate(const std::string&) { return binaryId.empty() ? documentId : binaryId; }
std::string KOReaderDocumentId::calculateFromFilename(const std::string&) { return documentId; }

SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition& pos) {
  mappedPositions.push_back(pos);
  return {"/body/DocFragment[1]/body/p[1]", localPercentage};
}

CrossPointPosition ProgressMapper::toCrossPoint(const std::shared_ptr<Epub>&, const SavedProgressPosition& saved,
                                                GfxRenderer&, int, int, int) {
  ++comparisons;
  mapLocked.push_back(fake_lock::held > 0);
  mapLent.push_back(fake_gfx::lent());
  const auto found = mappedByXPath.find(saved.xpath);
  const Mapped& mapped = found != mappedByXPath.end() ? found->second : remoteMapped;
  CrossPointPosition position{mapped.spine, mapped.page, mapped.total};
  position.hasResolvedSpineIndex = mapped.resolved;
  position.hasMappedPage = mapped.resolved;
  position.hasVisibleTextOffset = mapped.hasOffset;
  position.visibleTextOffset = mapped.offset;
  return position;
}

// The rich position only matters for a record that carries one; these answer none.
std::optional<CrossPointPosition> ProgressMapper::fromRichPosition(const std::shared_ptr<Epub>&,
                                                                   const KOReaderRichPosition&, GfxRenderer&, bool) {
  return std::nullopt;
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
  std::string remoteProgress = "x";
  int64_t remoteTimestamp = 5;
  // The record of another document id (the alternate one), when it has its own.
  struct Alternate {
    int status = 200;
    std::string progress = "y";
    float percentage = 0.8f;
    int64_t timestamp = 6;
  };
  std::map<std::string, Alternate> alternates;
  int64_t putTimestamp = 0;  // the "timestamp" of the answer to a progress PUT; 0: the answer has none
  std::string putRaw;        // not empty: the answer to a progress PUT, whatever it is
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
    const std::string id = path.substr(std::string("/syncs/progress/").size(), 32);
    const auto other = server.alternates.find(id);
    const int status = other != server.alternates.end() ? other->second.status : server.progressStatus;
    const std::string& progress = other != server.alternates.end() ? other->second.progress : server.remoteProgress;
    const float percentage = other != server.alternates.end() ? other->second.percentage : server.remotePercentage;
    const int64_t timestamp = other != server.alternates.end() ? other->second.timestamp : server.remoteTimestamp;
    response.status = status;
    char body[256];
    snprintf(body, sizeof(body), R"({"progress":"%s","percentage":%.2f,"device":"d","device_id":"i","timestamp":%lld})",
             progress.c_str(), static_cast<double>(percentage), static_cast<long long>(timestamp));
    response.body = status == 200 ? body : "";
  } else if (path == "/syncs/progress") {
    if (!server.putRaw.empty()) {
      response.body = server.putRaw;
    } else if (server.putTimestamp != 0) {
      response.body = "{\"timestamp\":" + std::to_string(server.putTimestamp) + "}";
    }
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

Result runWake(Probe& probe, wakeSync::Continuation& continuation, const unsigned long startedAt = START,
               const uint32_t limitMs = LIMIT) {
  GfxRenderer renderer;
  return wakeSync::run({.renderer = renderer,
                        .bookPath = BOOK,
                        .startedAt = static_cast<uint32_t>(startedAt),
                        .limitMs = limitMs,
                        .stop = stopRaised,
                        .onPhase = phaseAnnounced,
                        .context = &probe},
                       continuation);
}

Result runWake(Probe& probe, const unsigned long startedAt = START, const uint32_t limitMs = LIMIT) {
  wakeSync::Continuation continuation;
  return runWake(probe, continuation, startedAt, limitMs);
}

// The same run; the result goes to `result` and the continuation is returned.
wakeSync::Continuation runWake(Probe& probe, Result& result) {
  wakeSync::Continuation continuation;
  result = runWake(probe, continuation);
  return continuation;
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

std::string bytes(const std::vector<uint8_t>& values) { return std::string(values.begin(), values.end()); }

const std::string LOCAL_XPATH = "/body/DocFragment[1]/body/p[1]";      // what the fake mapper answers for a local page
const std::string OLD_PAGE = bytes({3, 0, 7, 0, 20, 0});               // progress.bin as SetUp saves it
const std::string FURTHER_6 = bytes({5, 0, 3, 0, 0, 0});               // the server's page: spine 5, page 3, count 0
const std::string FURTHER_10 = bytes({5, 0, 3, 0, 0, 0, 4, 3, 2, 1});  // the same with the text offset 0x01020304

std::string progressBin() { return fake::contents(fake_epub::cachePath + "/progress.bin"); }
bool hasProgressBin() { return fake::files.count(fake_epub::cachePath + "/progress.bin") != 0; }

std::string progressGetFor(const std::string& id) {
  return "GET /syncs/progress/" + id + "?position_kinds=locator,percentage";
}

// The progress requests only: the extensions and the reading data are not what most of these tests are about.
std::vector<std::string> progressTrace() {
  std::vector<std::string> out;
  for (const auto& entry : trace()) {
    if (entry.rfind("GET /syncs/progress/", 0) == 0 || entry == PROGRESS_PUT) out.push_back(entry);
  }
  return out;
}

Mapped at(const int spine, const int page) {
  Mapped mapped;
  mapped.resolved = true;
  mapped.spine = spine;
  mapped.page = page;
  return mapped;
}
Mapped atOffset(const int spine, const int page, const uint32_t offset) {
  Mapped mapped = at(spine, page);
  mapped.hasOffset = true;
  mapped.offset = offset;
  return mapped;
}

// The server holds a record further than the saved page 3/7 (0.5): page 5/3 and 0.75.
void serverFurther(const Mapped& mapped = at(5, 3)) {
  server.remotePercentage = 0.75f;
  remoteMapped = mapped;
}

void setSmart(const bool smart) {
  syncCredentials.syncBehavior = smart ? KOReaderSyncBehavior::SMART : KOReaderSyncBehavior::ASK_EVERY_TIME;
}

// What the server's record of the default document looks like to the seen records.
seenRecords::Record serverRecord() {
  return seenRecords::make(server.remoteProgress, server.remotePercentage, server.remoteTimestamp);
}
seenRecords::Record localRecord(const int64_t timestamp) { return seenRecords::make(LOCAL_XPATH, 0.5f, timestamp); }
seenRecords::Record oldRecord() { return seenRecords::make("old", 0.1f, 3); }

seenRecords::Match handled(const seenRecords::Record& record) { return seenRecords::match(documentId, record); }
void handleOldRecord() { EXPECT_TRUE(seenRecords::remember(documentId, oldRecord())); }

// One wake sync with everything the caller sees.
struct Woke {
  Result result = Result::DONE;
  wakeSync::Continuation continuation;
  Probe probe;
};
Woke wakeNow() {
  Woke woke;
  woke.continuation = runWake(woke.probe, woke.result);
  return woke;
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
    binaryId.clear();
    remoteMapped = Mapped{};
    mappedByXPath.clear();
    comparisons = 0;
    mapLocked.clear();
    mapLent.clear();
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

TEST_F(WakeSyncTest, MemoryThatDropsDuringTheProgressGetEndsBeforeTheUploadAndTheReadingData) {
  struct Drop {
    const char* name;
    size_t freeBytes, block;
    std::vector<std::string> sent;
  };
  // The gate before the upload sees both drops: the HTTP client's floor is lower (35000 free, 20000 in a block).
  const Drop drops[] = {{"below the client floor", 200000, 10000, {progressGet()}},
                        {"above the client floor", 37000, 100000, {progressGet()}}};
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
  // An equal position sends nothing: it only stores the record as handled.
  struct Case {
    const char* name;
    int status;
    float remote;
    bool puts;
  };
  const Case cases[] = {
      {"server ahead", 200, 0.75f, false}, {"equal", 200, 0.5f, false},     {"server behind", 200, 0.25f, true},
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

TEST_F(WakeSyncTest, AStopDuringTheProgressGetEndsBeforeTheUploadAndTheReadingData) {
  queueSession();
  Probe probe;
  seen.extra = [&probe](const fakehttp::Request&) { probe.stop = true; };

  EXPECT_EQ(runWake(probe), Result::STOPPED);

  EXPECT_EQ(trace(), (std::vector<std::string>{progressGet()})) << "the upload is not sent";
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

// ---- Continue from another device: what the wake sync does with a further server record ----

TEST_F(WakeSyncTest, TheDecisionTableCoversEveryAnswerComparisonFinishedBookRecordAndSyncBehavior) {
  using wakeSync::Action;
  using Match = seenRecords::Match;
  const KOReaderSyncClient::Error results[] = {KOReaderSyncClient::OK, KOReaderSyncClient::NOT_FOUND,
                                               KOReaderSyncClient::NETWORK_ERROR, KOReaderSyncClient::AUTH_FAILED};
  const ProgressComparison comparisonsList[] = {ProgressComparison::LocalAhead, ProgressComparison::Synchronized,
                                                ProgressComparison::RemoteAhead, ProgressComparison::Unknown};
  const Match matches[] = {Match::NONE, Match::SAME, Match::DIFFERENT};

  // The rows that matter, written out.
  EXPECT_EQ(wakeSync::decide(KOReaderSyncClient::OK, ProgressComparison::RemoteAhead, false, Match::DIFFERENT, true),
            Action::MOVE);
  EXPECT_EQ(wakeSync::decide(KOReaderSyncClient::OK, ProgressComparison::RemoteAhead, false, Match::NONE, true),
            Action::ASK);
  EXPECT_EQ(wakeSync::decide(KOReaderSyncClient::OK, ProgressComparison::RemoteAhead, false, Match::DIFFERENT, false),
            Action::ASK);
  EXPECT_EQ(wakeSync::decide(KOReaderSyncClient::OK, ProgressComparison::RemoteAhead, false, Match::SAME, false),
            Action::KEEP);
  EXPECT_EQ(wakeSync::decide(KOReaderSyncClient::OK, ProgressComparison::RemoteAhead, true, Match::DIFFERENT, true),
            Action::KEEP);

  int rows = 0;
  for (const auto result : results) {
    for (const auto comparison : comparisonsList) {
      for (const bool finished : {false, true}) {
        for (const Match match : matches) {
          for (const bool smart : {true, false}) {
            Action expected = Action::KEEP;
            if (result == KOReaderSyncClient::NOT_FOUND) {
              expected = Action::UPLOAD;
            } else if (result == KOReaderSyncClient::OK) {
              switch (comparison) {
                case ProgressComparison::LocalAhead:
                  expected = Action::UPLOAD;
                  break;
                case ProgressComparison::Synchronized:
                  expected = Action::REMEMBER;
                  break;
                case ProgressComparison::Unknown:
                  expected = Action::KEEP;
                  break;
                case ProgressComparison::RemoteAhead:
                  if (finished || match == Match::SAME) {
                    expected = Action::KEEP;
                  } else if (smart && match == Match::DIFFERENT) {
                    expected = Action::MOVE;
                  } else {
                    expected = Action::ASK;
                  }
                  break;
              }
            }
            ++rows;
            EXPECT_EQ(wakeSync::decide(result, comparison, finished, match, smart), expected)
                << "result=" << result << " comparison=" << static_cast<int>(comparison) << " finished=" << finished
                << " match=" << static_cast<int>(match) << " smart=" << smart;
          }
        }
      }
    }
  }
  EXPECT_EQ(rows, 4 * 4 * 2 * 3 * 2);
}

TEST_F(WakeSyncTest, SmartSyncMovesToAFurtherRecordAfterAnotherWasHandledWithoutUploadingAndNeverMovesTwice) {
  for (const bool withOffset : {true, false}) {
    SCOPED_TRACE(withOffset ? "with a text offset" : "without a text offset");
    SetUp();
    queueSession();
    handleOldRecord();
    serverFurther(withOffset ? atOffset(5, 3, 0x01020304) : at(5, 3));

    Woke first = wakeNow();

    EXPECT_EQ(first.result, Result::DONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()})) << "no PUT";
    EXPECT_EQ(progressBin(), withOffset ? FURTHER_10 : FURTHER_6);
    EXPECT_EQ(first.continuation.kind, wakeSync::Continuation::Kind::MOVED);
    EXPECT_EQ(first.continuation.localPercentage, 0.5f);
    EXPECT_EQ(first.continuation.remote.percentage, 0.75f);
    EXPECT_EQ(first.continuation.remote.progress, "x");
    EXPECT_EQ(first.continuation.remote.timestamp, 5);
    EXPECT_EQ(first.continuation.remote.document, documentId);
    EXPECT_EQ(first.continuation.position.spineIndex, 5);
    EXPECT_EQ(first.continuation.position.pageNumber, 3);
    EXPECT_EQ(first.continuation.position.hasVisibleTextOffset, withOffset);
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
    EXPECT_EQ(first.probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
    EXPECT_TRUE(has(trace(), SESSIONS)) << "the reading data still runs";
    EXPECT_EQ(comparisons, 1);
    expectAll(mapLocked, true, 1);
    expectAll(mapLent, true, 1);

    // The same server record again: the page is the server's now.
    fakehttp::requests.clear();
    Woke second = wakeNow();
    EXPECT_EQ(second.result, Result::DONE);
    EXPECT_EQ(second.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    EXPECT_EQ(progressBin(), withOffset ? FURTHER_10 : FURTHER_6);
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);

    // The page goes back: the record was handled, so it is neither taken again nor asked about.
    saveProgress({3, 0, 7, 0, 20, 0});
    fakehttp::requests.clear();
    Woke third = wakeNow();
    EXPECT_EQ(third.result, Result::DONE);
    EXPECT_EQ(third.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    EXPECT_EQ(progressBin(), OLD_PAGE);
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
  }
}

TEST_F(WakeSyncTest, ASmartMoveThatCannotBeSavedReportsNoMoveAndTheNextWakeTriesAgain) {
  handleOldRecord();
  serverFurther();
  fake::failWrite = 0;

  const Woke first = wakeNow();

  fake::failWrite = -1;
  EXPECT_EQ(first.continuation.kind, wakeSync::Continuation::Kind::NONE);
  EXPECT_EQ(progressBin(), OLD_PAGE);
  EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()})) << "the server is not moved back";
  EXPECT_EQ(handled(serverRecord()), seenRecords::Match::DIFFERENT);
  EXPECT_EQ(wakeNow().continuation.kind, wakeSync::Continuation::Kind::MOVED);
}

TEST_F(WakeSyncTest, SmartSyncWithNoRecordAsksOnceAndChangesNothingOnTheDevice) {
  serverFurther();

  const Woke woke = wakeNow();

  EXPECT_EQ(woke.result, Result::DONE);
  EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
  EXPECT_EQ(progressBin(), OLD_PAGE);
  EXPECT_EQ(handled(serverRecord()), seenRecords::Match::NONE);
  EXPECT_EQ(fake::files.count(seenRecords::PATH), 0u) << "nothing is remembered before the answer";
  EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::ASK);
  EXPECT_EQ(woke.continuation.localPercentage, 0.5f);
  EXPECT_EQ(woke.continuation.remote.percentage, 0.75f);
  EXPECT_EQ(woke.continuation.remote.document, documentId);
  EXPECT_EQ(woke.continuation.position.spineIndex, 5);
  EXPECT_EQ(woke.continuation.position.pageNumber, 3);
  EXPECT_EQ(woke.probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
}

TEST_F(WakeSyncTest, AskEveryTimeAsksForAFurtherRecordEvenWhenAnotherOneWasHandledAndKeepsThePage) {
  setSmart(false);
  handleOldRecord();
  serverFurther();

  const Woke woke = wakeNow();

  EXPECT_EQ(woke.result, Result::DONE);
  EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
  EXPECT_EQ(progressBin(), OLD_PAGE);
  EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::ASK);
  EXPECT_EQ(woke.continuation.remote.percentage, 0.75f);
  EXPECT_EQ(handled(serverRecord()), seenRecords::Match::DIFFERENT) << "the record is not handled yet";
  EXPECT_EQ(handled(oldRecord()), seenRecords::Match::SAME) << "the stored record stays";
}

TEST_F(WakeSyncTest, ALocalPageAheadOfTheServerIsUploadedInBothModesAndTheAnswersTimestampIsRemembered) {
  for (const bool smart : {true, false}) {
    SCOPED_TRACE(smart);
    SetUp();
    setSmart(smart);
    handleOldRecord();
    server.remotePercentage = 0.25f;
    remoteMapped = at(2, 5);
    server.putTimestamp = 77;

    const Woke woke = wakeNow();

    EXPECT_EQ(woke.result, Result::DONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet(), PROGRESS_PUT}));
    const JsonDocument put = parse(bodyOf(PROGRESS_PUT));
    EXPECT_EQ(put["document"].as<std::string>(), documentId);
    EXPECT_EQ(put["progress"].as<std::string>(), LOCAL_XPATH);
    EXPECT_EQ(put["percentage"].as<float>(), 0.5f);
    EXPECT_EQ(progressBin(), OLD_PAGE);
    EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(handled(localRecord(77)), seenRecords::Match::SAME);
    EXPECT_EQ(handled(localRecord(78)), seenRecords::Match::DIFFERENT) << "the timestamp of the answer counts";
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::DIFFERENT) << "the old server record is not the one handled";
    EXPECT_EQ(woke.probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
  }
}

TEST_F(WakeSyncTest, AnEqualPositionSendsNothingAndOnlyStoresTheServerRecordAsHandled) {
  struct Case {
    const char* name;
    Mapped mapped;
    float percentage;
  };
  const Case cases[] = {{"the same page", at(3, 7), 0.75f}, {"the same percentage", Mapped{}, 0.5f}};
  for (const bool smart : {true, false}) {
    for (const Case& c : cases) {
      SCOPED_TRACE(std::string(c.name) + (smart ? ", smart" : ", ask every time"));
      SetUp();
      setSmart(smart);
      remoteMapped = c.mapped;
      server.remotePercentage = c.percentage;

      const Woke woke = wakeNow();

      EXPECT_EQ(woke.result, Result::DONE);
      EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()})) << "no PUT";
      EXPECT_EQ(progressBin(), OLD_PAGE);
      EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::NONE);
      EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
      EXPECT_EQ(woke.probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
    }
  }
}

TEST_F(WakeSyncTest, AnUnknownComparisonKeepsThePageSendsNothingAndRemembersNothing) {
  for (const bool smart : {true, false}) {
    SCOPED_TRACE(smart);
    SetUp();
    setSmart(smart);
    handleOldRecord();
    localPercentage = NAN;  // and no mapped page on the server side

    const Woke woke = wakeNow();

    EXPECT_EQ(woke.result, Result::DONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    EXPECT_EQ(progressBin(), OLD_PAGE);
    EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::DIFFERENT) << "only the old record is stored";
    EXPECT_EQ(handled(oldRecord()), seenRecords::Match::SAME);
    EXPECT_EQ(woke.probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
  }
  SetUp();
  localPercentage = NAN;
  EXPECT_EQ(wakeNow().result, Result::DONE);
  EXPECT_EQ(fake::files.count(seenRecords::PATH), 0u) << "no file at all";
}

TEST_F(WakeSyncTest, ContinueThereSavesTheServersPageAndRemembersItAndAFailedWriteChangesNothing) {
  setSmart(false);
  serverFurther(atOffset(5, 3, 0x01020304));
  const Woke asked = wakeNow();
  ASSERT_EQ(asked.continuation.kind, wakeSync::Continuation::Kind::ASK);
  ASSERT_EQ(progressBin(), OLD_PAGE);
  const size_t requestsBefore = fakehttp::requests.size();

  EXPECT_TRUE(wakeSync::continueThere(BOOK, asked.continuation));

  EXPECT_EQ(fakehttp::requests.size(), requestsBefore) << "no request";
  EXPECT_EQ(progressBin(), FURTHER_10);
  EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
  fakehttp::requests.clear();
  const Woke later = wakeNow();
  EXPECT_EQ(later.continuation.kind, wakeSync::Continuation::Kind::NONE);
  EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
  EXPECT_EQ(progressBin(), FURTHER_10);

  // The write fails: the page and the records stay, and the wake sync asks again.
  SetUp();
  setSmart(false);
  serverFurther();
  const Woke again = wakeNow();
  ASSERT_EQ(again.continuation.kind, wakeSync::Continuation::Kind::ASK);
  fake::failWrite = 0;

  EXPECT_FALSE(wakeSync::continueThere(BOOK, again.continuation));

  fake::failWrite = -1;
  EXPECT_EQ(progressBin(), OLD_PAGE);
  EXPECT_EQ(handled(serverRecord()), seenRecords::Match::NONE);
  EXPECT_EQ(wakeNow().continuation.kind, wakeSync::Continuation::Kind::ASK);
}

TEST_F(WakeSyncTest, StayHereSendsNothingRemembersTheRecordAndAskedNothingAgainUntilANewerRecordComes) {
  for (const bool smart : {false, true}) {
    SCOPED_TRACE(smart ? "smart" : "ask every time");
    SetUp();
    setSmart(smart);
    serverFurther();
    const Woke asked = wakeNow();
    ASSERT_EQ(asked.continuation.kind, wakeSync::Continuation::Kind::ASK) << "no record: both ask";
    const size_t requestsBefore = fakehttp::requests.size();

    wakeSync::stayHere(asked.continuation);

    EXPECT_EQ(fakehttp::requests.size(), requestsBefore) << "no request";
    EXPECT_EQ(progressBin(), OLD_PAGE);
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);

    fakehttp::requests.clear();
    const Woke quiet = wakeNow();
    EXPECT_EQ(quiet.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    EXPECT_EQ(progressBin(), OLD_PAGE);

    // A newer record: another timestamp and another position.
    server.remoteProgress = "z";
    server.remoteTimestamp = 9;
    server.remotePercentage = 0.9f;
    remoteMapped = at(6, 1);
    fakehttp::requests.clear();
    const Woke newer = wakeNow();
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    if (smart) {
      EXPECT_EQ(newer.continuation.kind, wakeSync::Continuation::Kind::MOVED);
      EXPECT_EQ(progressBin(), bytes({6, 0, 1, 0, 0, 0}));
      EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
    } else {
      EXPECT_EQ(newer.continuation.kind, wakeSync::Continuation::Kind::ASK);
      EXPECT_EQ(progressBin(), OLD_PAGE);
      EXPECT_EQ(handled(serverRecord()), seenRecords::Match::DIFFERENT);
    }
    EXPECT_EQ(newer.continuation.remote.progress, "z");
    EXPECT_EQ(newer.continuation.remote.timestamp, 9);
  }
}

TEST_F(WakeSyncTest, APushBySyncOnSleepOrByTheManualSyncIsRememberedSoTheWakeAfterAPageBackDoesNothing) {
  for (const bool bySleep : {true, false}) {
    SCOPED_TRACE(bySleep ? "sync on sleep" : "manual push");
    SetUp();
    server.putTimestamp = 40;
    if (bySleep) {
      syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
      ASSERT_TRUE(syncEngine::prepareSleepSync());
      syncEngine::syncOnSleep();
      EXPECT_TRUE(has(trace(), PROGRESS_PUT));
    } else {
      KOReaderProgress progress;
      progress.document = documentId;
      progress.progress = LOCAL_XPATH;
      progress.percentage = 0.5f;
      EXPECT_EQ(syncEngine::push(progress), KOReaderSyncClient::OK);
    }
    EXPECT_EQ(handled(localRecord(40)), seenRecords::Match::SAME);

    // The server holds what was pushed. The reader went back to an earlier page.
    server.remoteProgress = LOCAL_XPATH;
    server.remotePercentage = 0.5f;
    server.remoteTimestamp = 40;
    remoteMapped = at(3, 7);
    saveProgress({2, 0, 5, 0, 20, 0});
    localPercentage = 0.3f;
    fakehttp::requests.clear();

    const Woke woke = wakeNow();

    EXPECT_EQ(woke.result, Result::DONE);
    EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::NONE) << "neither moved nor asked";
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()})) << "no PUT";
    EXPECT_EQ(progressBin(), bytes({2, 0, 5, 0, 20, 0}));
    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
  }
}

TEST_F(WakeSyncTest, ARecordThatSyncOnSleepOnlySawStillMovesOrAsksAtTheNextWake) {
  for (const bool smart : {true, false}) {
    SCOPED_TRACE(smart ? "smart, an older record was handled" : "ask every time");
    SetUp();
    setSmart(smart);
    if (smart) handleOldRecord();
    serverFurther();
    syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
    ASSERT_TRUE(syncEngine::prepareSleepSync());

    syncEngine::syncOnSleep();

    EXPECT_FALSE(has(trace(), PROGRESS_PUT)) << "the server is not moved back";
    EXPECT_EQ(handled(serverRecord()), smart ? seenRecords::Match::DIFFERENT : seenRecords::Match::NONE)
        << "a record that was only seen is not stored";
    fakehttp::requests.clear();

    const Woke woke = wakeNow();

    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    if (smart) {
      EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::MOVED);
      EXPECT_EQ(progressBin(), FURTHER_6);
    } else {
      EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::ASK);
      EXPECT_EQ(progressBin(), OLD_PAGE);
    }
  }
}

TEST_F(WakeSyncTest, ARecordTheManualSyncAppliedIsRememberedSoTheNextWakeDoesNothing) {
  for (const bool smart : {true, false}) {
    SCOPED_TRACE(smart);
    SetUp();
    setSmart(smart);
    serverFurther();
    KOReaderProgress remote;
    remote.progress = "x";
    remote.percentage = 0.75f;
    remote.timestamp = 5;

    remote.document = documentId;
    syncEngine::rememberHandled(remote);

    EXPECT_EQ(handled(serverRecord()), seenRecords::Match::SAME);
    const Woke woke = wakeNow();
    EXPECT_EQ(woke.result, Result::DONE);
    EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()}));
    EXPECT_EQ(progressBin(), OLD_PAGE);
  }
}

TEST_F(WakeSyncTest, APutAnswerWithoutATimestampOrThatIsNotJsonStillSucceedsAndTheRecordMatchesByPositionAlone) {
  struct Case {
    const char* name;
    std::string putRaw;
  };
  const Case cases[] = {
      {"no timestamp", ""}, {"an object without one", R"({"document":"d"})"}, {"not json", "created, thanks"}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    SetUp();
    server.putRaw = c.putRaw;

    const Woke woke = wakeNow();

    EXPECT_EQ(woke.result, Result::DONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet(), PROGRESS_PUT}));
    EXPECT_EQ(handled(localRecord(999)), seenRecords::Match::SAME) << "any server timestamp";
    EXPECT_EQ(handled(localRecord(1)), seenRecords::Match::SAME);
    EXPECT_EQ(handled(seenRecords::make("other", 0.5f, 999)), seenRecords::Match::DIFFERENT);
    EXPECT_EQ(handled(seenRecords::make(LOCAL_XPATH, 0.9f, 999)), seenRecords::Match::DIFFERENT);

    KOReaderProgress progress;
    progress.document = documentId;
    progress.progress = LOCAL_XPATH;
    progress.percentage = 0.5f;
    EXPECT_EQ(syncEngine::push(progress), KOReaderSyncClient::OK) << "the push itself succeeds too";
  }
}

TEST_F(WakeSyncTest, AFinishedBookKeepsItsPageAndNeitherAsksNorUploadsForAFurtherServerRecord) {
  for (const bool smart : {true, false}) {
    SCOPED_TRACE(smart ? "smart, an older record was handled" : "ask every time");
    SetUp();
    setSmart(smart);
    if (smart) handleOldRecord();
    saveProgress({10, 0, 7, 0, 0, 0});  // the spine index is the spine count
    serverFurther(at(9, 5));

    const Woke woke = wakeNow();

    EXPECT_EQ(woke.result, Result::DONE);
    EXPECT_EQ(comparisons, 1) << "the record was compared";
    EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::NONE);
    EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGet()})) << "no PUT";
    EXPECT_EQ(progressBin(), bytes({10, 0, 7, 0, 0, 0}));
    EXPECT_EQ(handled(serverRecord()), smart ? seenRecords::Match::DIFFERENT : seenRecords::Match::NONE);
    EXPECT_EQ(woke.probe.phases, (std::vector<Phase>{Phase::PROGRESS, Phase::READING_DATA}));
  }
}

TEST_F(WakeSyncTest, SmartSyncMovesToTheAlternateDocumentsFurtherRecordAndAskEveryTimeSendsOnlyOneGet) {
  const std::string primary = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  const std::string alternate = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
  for (const bool smart : {true, false}) {
    SCOPED_TRACE(smart ? "smart" : "ask every time");
    SetUp();
    setSmart(smart);
    documentId = primary;
    binaryId = alternate;
    server.remoteProgress = "x";
    server.remotePercentage = 0.6f;
    server.alternates[alternate] = {200, "y", 0.8f, 6};
    mappedByXPath["x"] = at(4, 1);
    mappedByXPath["y"] = at(6, 2);
    handleOldRecord();

    const Woke woke = wakeNow();

    EXPECT_EQ(woke.result, Result::DONE);
    if (smart) {
      EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGetFor(primary), progressGetFor(alternate)}));
      EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::MOVED);
      EXPECT_EQ(woke.continuation.remote.progress, "y") << "the alternate record is the one moved to";
      EXPECT_FLOAT_EQ(woke.continuation.remote.percentage, 0.8f);
      EXPECT_EQ(progressBin(), bytes({6, 0, 2, 0, 0, 0}));
      EXPECT_EQ(seenRecords::match(alternate, seenRecords::make("y", 0.8f, 6)), seenRecords::Match::SAME);
      EXPECT_EQ(handled(seenRecords::make("y", 0.8f, 6)), seenRecords::Match::DIFFERENT) << "the old one stays";
      EXPECT_EQ(comparisons, 2) << "both records were mapped";
    } else {
      EXPECT_EQ(progressTrace(), (std::vector<std::string>{progressGetFor(primary)})) << "only one GET";
      EXPECT_EQ(woke.continuation.kind, wakeSync::Continuation::Kind::ASK);
      EXPECT_EQ(woke.continuation.remote.progress, "x");
      EXPECT_EQ(progressBin(), OLD_PAGE);
      EXPECT_EQ(comparisons, 1);
    }
  }
}

TEST_F(WakeSyncTest, StayHereForAnAlternateRecordHoldsAfterALaterUploadUnderTheConfiguredId) {
  documentId = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  binaryId = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
  setSmart(true);
  server.remoteProgress = "x";
  server.remotePercentage = 0.2f;
  server.alternates[binaryId] = {200, "y", 0.8f, 6};
  mappedByXPath["x"] = at(1, 1);
  mappedByXPath["y"] = at(6, 2);
  const Woke asked = wakeNow();
  ASSERT_EQ(asked.continuation.kind, wakeSync::Continuation::Kind::ASK);
  wakeSync::stayHere(asked.continuation);

  syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
  ASSERT_TRUE(syncEngine::prepareSleepSync());
  fakehttp::requests.clear();
  syncEngine::syncOnSleep();
  ASSERT_TRUE(has(trace(), PROGRESS_PUT));
  const Woke later = wakeNow();

  EXPECT_EQ(later.continuation.kind, wakeSync::Continuation::Kind::NONE);
  EXPECT_EQ(progressBin(), OLD_PAGE);
}

TEST_F(WakeSyncTest, ALimitAStopOrLowMemoryAfterTheGetStillReturnsTheContinuationOfTheMoveOrTheQuestion) {
  enum class End { LOW_MEMORY, TIME_LIMIT, STOP };
  struct Case {
    const char* name;
    End end;
    Result result;
  };
  const Case ends[] = {{"low memory", End::LOW_MEMORY, Result::LOW_MEMORY},
                       {"time limit", End::TIME_LIMIT, Result::TIME_LIMIT},
                       {"stop", End::STOP, Result::STOPPED}};
  for (const bool smart : {true, false}) {
    for (const Case& c : ends) {
      SCOPED_TRACE(std::string(c.name) + (smart ? ", a move" : ", a question"));
      SetUp();
      setSmart(smart);
      if (smart) handleOldRecord();
      serverFurther();
      Probe probe;
      seen.extra = [&probe, &c](const fakehttp::Request&) {
        if (c.end == End::LOW_MEMORY) fake_heap::freeBytes = 1000;
        if (c.end == End::TIME_LIMIT) fake_arduino::ticks += LIMIT;
        if (c.end == End::STOP) probe.stop = true;
      };
      wakeSync::Continuation continuation;

      EXPECT_EQ(runWake(probe, continuation), c.result);

      EXPECT_EQ(trace(), (std::vector<std::string>{progressGet()}));
      EXPECT_EQ(probe.phases, (std::vector<Phase>{Phase::PROGRESS})) << "no reading data phase";
      EXPECT_EQ(continuation.kind, smart ? wakeSync::Continuation::Kind::MOVED : wakeSync::Continuation::Kind::ASK);
      EXPECT_EQ(continuation.remote.percentage, 0.75f);
      EXPECT_EQ(continuation.remote.document, documentId);
      EXPECT_EQ(progressBin(), smart ? FURTHER_6 : OLD_PAGE);
      EXPECT_EQ(handled(serverRecord()), smart ? seenRecords::Match::SAME : seenRecords::Match::NONE);
      EXPECT_EQ(fake_lock::held, 0);
      EXPECT_FALSE(fake_gfx::lent());
    }
  }
}

TEST_F(WakeSyncTest, WithoutAKeptClockSyncOnSleepAndAPushSendTheSameRequestsAndStoreNoRecord) {
  const auto scenario = [this](const bool keepsClock) {
    SetUp();
    fake::keepsClock = keepsClock;
    server.putTimestamp = 40;
    syncEngine::noteSleepBook(BOOK, CrossPointPosition{3, 7, 20});
    EXPECT_TRUE(syncEngine::prepareSleepSync());
    syncEngine::syncOnSleep();
    KOReaderProgress progress;
    progress.document = documentId;
    progress.progress = LOCAL_XPATH;
    progress.percentage = 0.5f;
    EXPECT_EQ(syncEngine::push(progress), KOReaderSyncClient::OK);
    return trace();
  };

  const std::vector<std::string> withClock = scenario(true);
  EXPECT_EQ(fake::files.count(seenRecords::PATH), 1u) << "the control run does store the record";

  const std::vector<std::string> withoutClock = scenario(false);

  EXPECT_EQ(withoutClock, withClock);
  EXPECT_TRUE(has(withoutClock, PROGRESS_PUT));
  for (const auto& entry : fake::files) {
    EXPECT_EQ(entry.first.find("sync_seen"), std::string::npos) << entry.first;
  }
}

TEST_F(WakeSyncTest, APowerCutDuringASmartMoveLeavesTheOldOrTheNewPageAndTheNextWakeNeverLosesTheServersPosition) {
  const auto arrange = [this](const bool half) {
    SetUp();
    handleOldRecord();
    serverFurther();
    fake::resetCut();
    fake::cutHalf = half;
  };

  arrange(false);
  Woke uncut = wakeNow();
  ASSERT_EQ(uncut.continuation.kind, wakeSync::Continuation::Kind::MOVED);
  ASSERT_EQ(progressBin(), FURTHER_6);
  const int mutations = fake::mutations;
  ASSERT_GT(mutations, 4) << "the page and the record are written";

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= mutations; ++cut) {
      SCOPED_TRACE("cut after " + std::to_string(cut) + " mutations" + (half ? ", half write" : ""));
      arrange(half);
      fake::cutAfter = cut;

      const Woke cutRun = wakeNow();
      (void)cutRun;

      const std::string progressPath = fake_epub::cachePath + "/progress.bin";
      const bool present = hasProgressBin();
      if (present) {
        EXPECT_TRUE(progressBin() == OLD_PAGE || progressBin() == FURTHER_6) << "never a torn page";
      } else {
        // Only ProgressFile's own window between its remove and its rename: the new page is complete in the temp file.
        EXPECT_EQ(fake::contents(progressPath + ".tmp"), FURTHER_6);
      }

      // Power back on: the same server record.
      fake::resetCut();
      fakehttp::requests.clear();
      const Woke next = wakeNow();

      if (present) {
        EXPECT_TRUE(progressBin() == FURTHER_6 || next.continuation.kind != wakeSync::Continuation::Kind::NONE)
            << "the server's position is neither lost nor ignored";
        EXPECT_NE(next.continuation.kind, wakeSync::Continuation::Kind::ASK)
            << "the record was taken over or is equal: never a question";
        EXPECT_FALSE(has(trace(), PROGRESS_PUT)) << "the server is never moved back";
      }
    }
  }
}
