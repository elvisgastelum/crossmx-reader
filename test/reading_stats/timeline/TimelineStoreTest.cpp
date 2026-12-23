#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "StatsPull.h"
#include "StatsRefresh.h"
#include "TimelineStore.h"
#include "UploadState.h"
#include "sync/SyncRequest.h"

// Every operator new goes through here, so the HalMemory stub sees the store come and go.
namespace {
constexpr size_t BLOCK_HEADER = alignof(std::max_align_t);

void* countedNew(const size_t size) noexcept {
  auto* block = static_cast<char*>(std::malloc(BLOCK_HEADER + size));
  if (!block) return nullptr;
  std::memcpy(block, &size, sizeof(size));
  fakeheap::used += size;
  if (fakeheap::used > fakeheap::peak) fakeheap::peak = fakeheap::used;
  return block + BLOCK_HEADER;
}

void countedDelete(void* pointer) noexcept {
  if (!pointer) return;
  char* block = static_cast<char*>(pointer) - BLOCK_HEADER;
  size_t size;
  std::memcpy(&size, block, sizeof(size));
  fakeheap::used -= size;
  std::free(block);
}
}  // namespace

void* operator new(const size_t size) {
  void* pointer = countedNew(size);
  if (!pointer) std::abort();
  return pointer;
}
void* operator new[](const size_t size) { return operator new(size); }
void* operator new(const size_t size, const std::nothrow_t&) noexcept { return countedNew(size); }
void* operator new[](const size_t size, const std::nothrow_t&) noexcept { return countedNew(size); }
void operator delete(void* pointer) noexcept { countedDelete(pointer); }
void operator delete[](void* pointer) noexcept { countedDelete(pointer); }
void operator delete(void* pointer, size_t) noexcept { countedDelete(pointer); }
void operator delete[](void* pointer, size_t) noexcept { countedDelete(pointer); }
void operator delete(void* pointer, const std::nothrow_t&) noexcept { countedDelete(pointer); }
void operator delete[](void* pointer, const std::nothrow_t&) noexcept { countedDelete(pointer); }

namespace {

constexpr int64_t EPOCH = 946684800;  // 2000-01-01 00:00 UTC, day 0
constexpr int32_t TODAY = 9801;       // 2026-11-01
constexpr int32_t FIRST = TODAY - 83;
const std::string LOG = SessionLogReader::LOG_PATH;

std::string docId(const size_t n) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032zx", n);
  return doc;
}

SessionLogReader::Session session(const int32_t day, const std::string& doc, const uint32_t seconds,
                                  const uint16_t from = 1000, const uint16_t to = 1200,
                                  const std::string& title = "Local") {
  SessionLogReader::Session s{};
  std::snprintf(s.doc, sizeof(s.doc), "%s", doc.c_str());
  std::snprintf(s.title, sizeof(s.title), "%s", title.c_str());
  s.start = EPOCH + int64_t{day} * 86400 + 8 * 3600;
  s.seconds = seconds;
  s.fromBp = from;
  s.toBp = to;
  return s;
}

struct Device {
  std::unique_ptr<statsParsers::DeviceBooks> rows = std::make_unique<statsParsers::DeviceBooks>();
  std::unique_ptr<statsParsers::DeviceDays> days = std::make_unique<statsParsers::DeviceDays>();

  explicit Device(const char* id, const int32_t newest = TODAY) {
    std::memset(rows.get(), 0, sizeof(*rows));
    std::strcpy(rows->deviceId, id);
    statsParsers::clearDeviceDays(*days, id);
    days->newestDay = newest;
  }
  uint8_t book(const std::string& doc, const char* title = "Server") {
    std::strcpy(rows->books[rows->count].document, doc.c_str());
    std::strcpy(rows->books[rows->count].title, title);
    return rows->count++;
  }
  void day(const uint8_t book, const int32_t day, const uint16_t seconds) {
    days->days[days->count++] = {book, static_cast<uint8_t>(days->newestDay - day), seconds};
  }
};

std::string documentOf(const TimelineStore& store, const TimelineStore::Entry& entry) {
  char doc[33];
  store.document(entry, doc);
  return doc;
}

void expectSortedAndUnique(const TimelineStore& store) {
  std::set<std::pair<int, std::string>> seen;
  for (size_t i = 0; i < store.size(); i++) {
    if (i > 0) EXPECT_GE(store.entry(i - 1).day, store.entry(i).day) << i;
    EXPECT_TRUE(seen.insert({store.entry(i).day, documentOf(store, store.entry(i))}).second) << i;
  }
}

TEST(TimelineStore, SplitsABookPerDayNewestFirst) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY - 2, docId(1), 600, 1000, 1500));
  store.addSession(session(TODAY - 1, docId(1), 1200, 1500, 2000));
  store.addSession(session(TODAY, docId(1), 1800, 2000, 2600));
  ASSERT_EQ(store.size(), 3u);
  const uint32_t minutes[] = {30, 20, 10};
  const uint16_t from[] = {2000, 1500, 1000};
  const uint16_t to[] = {2600, 2000, 1500};
  for (size_t i = 0; i < 3; i++) {
    const auto& entry = store.entry(i);
    EXPECT_EQ(entry.day, TODAY - static_cast<int32_t>(i));
    EXPECT_EQ(entry.minutes(), minutes[i]);
    EXPECT_EQ(entry.fromBp, from[i]);
    EXPECT_EQ(entry.toBp, to[i]);
    EXPECT_TRUE(entry.percentKnown());
    EXPECT_FALSE(entry.finished);
    EXPECT_STREQ(store.title(entry), "Local");
    EXPECT_EQ(documentOf(store, entry), docId(1));
  }
  EXPECT_FALSE(store.truncated());
}

TEST(TimelineStore, JoinsTheSessionsOfOneDayAndTheNewestTitleWins) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY, docId(1), 600, 3800, 4000, "Old"));
  store.addSession(session(TODAY, docId(1), 600, 4000, 4400, "New"));
  store.addSession(session(TODAY, docId(1), 60, 4400, 4400, ""));
  ASSERT_EQ(store.size(), 1u);
  EXPECT_EQ(store.entry(0).seconds, 1260u);
  EXPECT_EQ(store.entry(0).fromBp, 3800u);
  EXPECT_EQ(store.entry(0).toBp, 4400u);
  EXPECT_STREQ(store.title(store.entry(0)), "New");
}

TEST(TimelineStore, FinishedFollowsTheSharedRule) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY, docId(1), 600, 9000, 9799));
  store.addSession(session(TODAY, docId(2), 600, 9000, 9800));
  store.addSession(session(TODAY, docId(2), 600, 9800, 9900));
  store.addSession(session(TODAY, docId(3), 600, 10000, 10000));  // only reopened
  ASSERT_EQ(store.size(), 3u);
  EXPECT_FALSE(store.entry(0).finished);
  EXPECT_TRUE(store.entry(1).finished);
  EXPECT_FALSE(store.entry(2).finished);
}

TEST(TimelineStore, OnlyTheFirstFinishCounts) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY - 1, docId(1), 600, 9850, 9900));
  store.addSession(session(TODAY, docId(1), 600, 9900, 10000));
  store.addSession(session(TODAY - 2, docId(1), 600, 9700, 9850));  // dated late, so logged last
  ASSERT_EQ(store.size(), 3u);
  EXPECT_FALSE(store.entry(0).finished);
  EXPECT_FALSE(store.entry(1).finished);
  EXPECT_TRUE(store.entry(2).finished);
}

TEST(TimelineStore, KeepsTheLast84Days) {
  TimelineStore store(TODAY);
  for (const int32_t day : {FIRST - 1, FIRST, TODAY, TODAY + 1, TODAY + 2})
    store.addSession(session(day, docId(1), 600));
  SessionLogReader::Session undated = session(TODAY, docId(1), 600);
  undated.start = 5000;
  store.addSession(undated);
  ASSERT_EQ(store.size(), 3u);
  EXPECT_EQ(store.entry(0).day, TODAY + 1);
  EXPECT_EQ(store.entry(2).day, FIRST);
  EXPECT_FALSE(store.truncated());  // days outside the window are not missing
}

TEST(TimelineStore, WithoutATodayTheWindowEndsAtTheNewestDay) {
  TimelineStore store(StatsMath::NO_DAY);
  store.addSession(session(TODAY - 100, docId(1), 600));
  store.addSession(session(FIRST, docId(1), 600));
  store.addSession(session(TODAY, docId(1), 600));
  store.addSession(session(FIRST - 1, docId(1), 600));
  ASSERT_EQ(store.size(), 2u);
  EXPECT_EQ(store.entry(0).day, TODAY);
  EXPECT_EQ(store.entry(1).day, FIRST);
  EXPECT_FALSE(store.truncated());
}

TEST(TimelineStore, OtherReadersAddTimeWithoutAPercent) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY, docId(0xab), 600, 1000, 1200));
  Device other("DEV00001");
  const uint8_t shared = other.book("000000000000000000000000000000AB");  // the same hash in upper case
  const uint8_t alone = other.book(docId(2), "Only there");
  other.day(shared, TODAY, 300);
  other.day(shared, TODAY - 1, 900);
  other.day(alone, TODAY - 1, 1200);
  store.addDevice(*other.rows, *other.days);
  ASSERT_EQ(store.size(), 3u);
  EXPECT_EQ(store.entry(0).seconds, 900u);
  EXPECT_EQ(store.entry(0).fromBp, 1000u);
  EXPECT_STREQ(store.title(store.entry(0)), "Local");
  for (size_t i = 1; i < 3; i++) {
    EXPECT_FALSE(store.entry(i).percentKnown());
    EXPECT_EQ(store.entry(i).toBp, TimelineStore::UNKNOWN_BP);
    EXPECT_FALSE(store.entry(i).finished);
  }
  EXPECT_EQ(store.entry(1).minutes(), 15u);
  EXPECT_STREQ(store.title(store.entry(2)), "Only there");
  EXPECT_FALSE(store.truncated());
}

TEST(TimelineStore, ReportsWhatTheServerCacheLeftOut) {
  {
    TimelineStore store(TODAY);
    store.addSession(session(TODAY - 60, docId(1), 600));
    Device other("DEV00001");
    other.day(other.book(docId(2)), TODAY, 60);
    other.days->cutDay = TODAY - 50;
    store.addDevice(*other.rows, *other.days);
    EXPECT_EQ(store.cutDay(), TODAY - 50);
    // The local days before it stay, and more can join them.
    store.addSession(session(TODAY - 61, docId(1), 600));
    EXPECT_EQ(store.size(), 3u);
  }
  {
    TimelineStore store(TODAY);
    Device other("DEV00001", TODAY - 80);
    other.days->cutDay = FIRST - 1;  // outside the window
    store.addDevice(*other.rows, *other.days);
    EXPECT_FALSE(store.truncated());
    other.rows->cut = true;
    store.addDevice(*other.rows, *other.days);
    EXPECT_TRUE(store.othersCut());
    EXPECT_EQ(store.cutDay(), StatsMath::NO_DAY);
  }
}

TEST(TimelineStore, AReaderWithAWrongClockHidesNoCut) {
  TimelineStore store(TODAY);
  Device wrong("DEV00001", TODAY + 400);
  wrong.days->cutDay = TODAY + 350;
  store.addDevice(*wrong.rows, *wrong.days);
  EXPECT_TRUE(store.othersCut());
  for (size_t b = 0; b < TimelineStore::MAX_BOOKS + 1; b++) {
    store.addSession(session(TODAY - static_cast<int32_t>(b), docId(b), 600));
  }
  EXPECT_EQ(store.cutDay(), TODAY - static_cast<int32_t>(TimelineStore::MAX_BOOKS));
}

TEST(TimelineStore, SecondsStopAtTheirLimit) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY, docId(1), 70000));
  store.addSession(session(TODAY, docId(1), 70000));
  EXPECT_EQ(store.entry(0).seconds, UINT16_MAX);
}

TEST(TimelineStore, ALongTitleIsCutAtACharacter) {
  TimelineStore store(TODAY);
  std::string title;
  for (int i = 0; i < 26; i++) title += "\xE3\x81\x82";  // 78 bytes
  store.addSession(session(TODAY, docId(1), 60, 0, 10, title));
  const std::string kept = store.title(store.entry(0));
  EXPECT_EQ(kept, title.substr(0, 60) + "\xE2\x80\xA6");
  store.addSession(session(TODAY, docId(1), 60, 0, 10, std::string(63, 'a')));
  EXPECT_EQ(store.title(store.entry(0)), std::string(63, 'a'));
}

// 84 days, each with 3 local books and 2 on each of 4 other readers, in the order load() adds them.
TEST(TimelineStore, ManyBooksAndReadersStayUnderTheCapAndTheOldestDaysGo) {
  static_assert(sizeof(TimelineStore) <= TimelineStore::MAX_BYTES);
  TimelineStore store(TODAY);
  std::map<int32_t, std::map<std::string, uint32_t>> expected;
  for (int32_t day = FIRST; day <= TODAY; day++) {
    for (size_t b = 0; b < 3; b++) {
      const std::string doc = docId(100 + (day - FIRST) / 6 * 3 + b);  // new books every 6 days
      store.addSession(session(day, doc, 600));
      expected[day][doc] += 600;
      ASSERT_LE(store.size(), TimelineStore::MAX_ENTRIES);
    }
  }
  for (int d = 0; d < 4; d++) {
    Device other(("DEV0000" + std::to_string(d)).c_str());
    for (size_t b = 0; b < 2; b++) {
      const std::string doc = docId(500 + d * 2 + b);
      const uint8_t book = other.book(doc);
      for (int32_t day = FIRST; day <= TODAY; day++) {
        other.day(book, day, 120);
        expected[day][doc] += 120;
      }
    }
    store.addDevice(*other.rows, *other.days);
    ASSERT_LE(store.size(), TimelineStore::MAX_ENTRIES);
  }
  expectSortedAndUnique(store);
  EXPECT_TRUE(store.truncated());
  EXPECT_FALSE(store.othersCut());
  const int32_t cut = store.cutDay();
  ASSERT_GT(cut, FIRST);
  // 11 books a day: the newest 21 days fit.
  EXPECT_EQ(cut, TODAY - 21);
  std::map<int32_t, std::map<std::string, uint32_t>> kept;
  for (size_t i = 0; i < store.size(); i++) {
    kept[store.entry(i).day][documentOf(store, store.entry(i))] = store.entry(i).seconds;
  }
  EXPECT_EQ(kept.begin()->first, cut + 1);
  for (int32_t day = cut + 1; day <= TODAY; day++) EXPECT_EQ(kept[day], expected[day]) << day;
}

TEST(TimelineStore, TheBookCapDropsTheOldestDaysToo) {
  TimelineStore store(TODAY);
  // One new book a day.
  for (int32_t day = FIRST; day <= TODAY; day++) store.addSession(session(day, docId(day), 600));
  EXPECT_EQ(store.size(), TimelineStore::MAX_BOOKS);
  EXPECT_EQ(store.cutDay(), TODAY - static_cast<int32_t>(TimelineStore::MAX_BOOKS));
  for (size_t i = 0; i < store.size(); i++) EXPECT_EQ(documentOf(store, store.entry(i)), docId(store.entry(i).day));
  // A dropped day does not come back in part.
  store.addSession(session(store.cutDay(), docId(TODAY), 600));
  EXPECT_EQ(store.size(), TimelineStore::MAX_BOOKS);
}

TEST(TimelineStore, OneDayWithTooManyBooksKeepsTheFirst) {
  TimelineStore store(TODAY);
  store.addSession(session(TODAY - 1, docId(1000), 600));
  for (size_t b = 0; b < TimelineStore::MAX_BOOKS + 5; b++) store.addSession(session(TODAY, docId(b), 600));
  EXPECT_EQ(store.size(), TimelineStore::MAX_BOOKS);
  EXPECT_EQ(store.cutDay(), TODAY);
  store.addSession(session(TODAY + 1, docId(2000), 600));  // a newer day still gets in
  EXPECT_EQ(store.size(), 1u);
  EXPECT_EQ(store.entry(0).day, TODAY + 1);
}

// ---- load() ----

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RS_FIXTURES) + "/" + name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

class TimelineLoad : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::chipNow = 0;
    fake::now = EPOCH + int64_t{TODAY} * 86400 + 43200;
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
    fake::failReplace = false;
    appendLog(TODAY - 1, docId(1), 1200, 3800, 4400);
    appendLog(TODAY, docId(1), 600, 4400, 4500);
  }

  static void appendLog(const int32_t day, const std::string& doc, const uint32_t seconds, const int from,
                        const int to) {
    fake::add(LOG, fake::contents(LOG) + "{\"doc\":\"" + doc +
                       "\",\"start\":" + std::to_string(EPOCH + int64_t{day} * 86400 + 3600) +
                       ",\"secs\":" + std::to_string(seconds) + ",\"tz\":0,\"from\":" + std::to_string(from) +
                       ",\"to\":" + std::to_string(to) + ",\"title\":\"Local\",\"path\":\"/b.epub\"}\n");
  }

  // A refresh whose one other device, A1B2C3D4 of the summary fixture, read these books on 2026-10-31.
  static void syncOneDevice(const bool booksFail = false) {
    fakehttp::reply(200, fixture("auth/probe_offered.json"));
    fakehttp::reply(200, "{}");
    fakehttp::reply(200, fixture("auth/counters_ack.json"));
    fakehttp::reply(200, fixture("auth/counters_ack.json"));
    fakehttp::reply(200, fixture("get/summary.json"));
    fakehttp::reply(200, fixture("get/overview.json"));
    fakehttp::reply(200, fixture("get/activity.json"));
    fakehttp::reply(200, fixture("get/device_stats.json"));
    std::string body = "{\"items\":[";
    for (size_t n = 1; n <= 2; n++) {
      body += std::string(n > 1 ? "," : "") + "{\"device_id\":\"A1B2C3D4\",\"document\":\"" + docId(n) +
              "\",\"title\":\"Server\",\"author\":null,\"stats\":{\"sessions\":2,\"seconds\":600,\"pages\":10,"
              "\"daily\":[{\"date\":\"2026-10-31\",\"seconds\":300}]}}";
    }
    fakehttp::reply(booksFail ? 500 : 200, body + "],\"next\":null}");
    fakehttp::reply(404, "");
    SyncRequest sync;
    ASSERT_EQ(refreshStats(sync), StatsPull::State::OK);
    fakehttp::reset();
  }
};

TEST_F(TimelineLoad, MergesTheLogAndTheCacheOfflineAndWritesNothing) {
  syncOneDevice();
  std::map<std::string, std::string> before;
  for (const auto& [path, node] : fake::files) before[path] = fake::contents(path);
  const auto store = TimelineStore::load(TODAY);
  ASSERT_NE(store, nullptr);
  ASSERT_EQ(store->size(), 3u);
  EXPECT_EQ(store->entry(0).day, TODAY);
  EXPECT_EQ(store->entry(0).seconds, 600u);
  EXPECT_EQ(store->entry(1).day, TODAY - 1);
  EXPECT_EQ(store->entry(1).seconds, 1500u);
  EXPECT_EQ(store->entry(1).fromBp, 3800u);
  EXPECT_STREQ(store->title(store->entry(1)), "Local");
  EXPECT_EQ(store->entry(2).day, TODAY - 1);
  EXPECT_FALSE(store->entry(2).percentKnown());
  EXPECT_STREQ(store->title(store->entry(2)), "Server");
  EXPECT_FALSE(store->truncated());
  EXPECT_TRUE(fakehttp::requests.empty());
  std::map<std::string, std::string> after;
  for (const auto& [path, node] : fake::files) after[path] = fake::contents(path);
  EXPECT_EQ(after, before);  // the session log and counter_id among them
  EXPECT_TRUE(before.count(LOG) && before.count(UploadState::PATH) && before.count(StatsPull::PATH));
}

TEST_F(TimelineLoad, AListedReaderWithoutCachedBooksIsReported) {
  syncOneDevice(true);
  const auto store = TimelineStore::load(TODAY);
  ASSERT_NE(store, nullptr);
  EXPECT_EQ(store->size(), 2u);
  EXPECT_TRUE(store->othersCut());
}

TEST_F(TimelineLoad, WithoutAServerCacheThisReaderIsWhole) {
  const auto store = TimelineStore::load(TODAY);
  ASSERT_NE(store, nullptr);
  EXPECT_EQ(store->size(), 2u);
  EXPECT_FALSE(store->truncated());
}

TEST_F(TimelineLoad, FreesEverythingAndStaysUnderItsPeak) {
  syncOneDevice();
  const size_t freeBefore = HalMemory::getDefaultHeap().freeBytes;
  const size_t usedBefore = fakeheap::used;
  fakeheap::peak = fakeheap::used;
  auto store = TimelineStore::load(TODAY);
  ASSERT_NE(store, nullptr);
  // While the screen is open: the one block.
  EXPECT_EQ(freeBefore - HalMemory::getDefaultHeap().freeBytes, sizeof(TimelineStore));
  // Short strings of the account and device id come on top while loading.
  EXPECT_LE(fakeheap::peak - usedBefore, TimelineStore::LOAD_PEAK_BYTES + 512);
  store.reset();
  EXPECT_EQ(HalMemory::getDefaultHeap().freeBytes, freeBefore);
}

}  // namespace
