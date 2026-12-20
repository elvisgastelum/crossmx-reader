#include <HalStorage.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "HeldSessions.h"
#include "PageSidecar.h"
#include "SessionLogReader.h"
#include "sync/ReadingSessionLog.h"

using heldSessions::Added;
using heldSessions::Held;

namespace {

constexpr int64_t OFFSET_A = 1780000000;  // a date in 2026, as a first sync would give
constexpr int64_t OFFSET_B = 1780086400;  // one day later: a different step
constexpr char LOG_PATH[] = "/.crosspoint/reading_sessions.jsonl";

// Sets every undated record's manual start to rawStart + offset, as applyManualStarts with a fixed shift.
bool applyOffset(int64_t offset, uint32_t generation) {
  return heldSessions::applyManualStarts(
      [](void* context, const Held& held, int64_t& start) {
        start = held.rawStart + *static_cast<int64_t*>(context);
        return true;
      },
      &offset, generation);
}

Held make(const int64_t raw, const uint32_t span = 1, const uint16_t pages = 7) {
  Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = 2;
  held.rawEnd = raw + 120;
  held.seconds = 120;
  held.pages = pages;
  held.startBp = 100;
  held.endBp = 250;
  char hex[33];
  snprintf(hex, sizeof(hex), "%032llx", static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(hex, sizeof(hex), "%032llx", static_cast<unsigned long long>(raw) * 3);
  heldSessions::docFromHex(hex, held.pluginDoc);
  held.hasPluginDoc = true;
  snprintf(held.title, sizeof(held.title), "Book %lld", static_cast<long long>(raw));
  snprintf(held.path, sizeof(held.path), "/books/%lld.epub", static_cast<long long>(raw));
  return held;
}

struct Dating {
  int64_t offset = OFFSET_A;
  int calls = 0;
  bool accept = true;
  int64_t only = 0;  // when set, only this raw start is dated
};

bool dateIt(void* context, const Held& held, int64_t& out) {
  auto& dating = *static_cast<Dating*>(context);
  ++dating.calls;
  if (!dating.accept || (dating.only != 0 && held.rawStart != dating.only)) return false;
  out = held.rawStart + dating.offset;
  return true;
}

std::vector<Held> all() {
  std::vector<Held> out;
  EXPECT_TRUE(heldSessions::forEach(
      [](void* context, const Held& held) {
        static_cast<std::vector<Held>*>(context)->push_back(held);
        return true;
      },
      &out));
  return out;
}

std::vector<SessionLogReader::Session> logSessions() {
  std::vector<SessionLogReader::Session> out;
  SessionLogReader reader;
  EXPECT_TRUE(reader.open(0));
  SessionLogReader::Session session;
  while (reader.next(session)) out.push_back(session);
  return out;
}

size_t sidecarRecords() {
  const size_t bytes = fake::contents(PageSidecar::PATH).size();
  return bytes == 0 ? 0 : (bytes - 1) / PageSidecar::RECORD_SIZE;
}

std::vector<uint8_t>& heldBytes() { return fake::files[heldSessions::PATH]->bytes; }

class HeldSessionsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::resetCut();
  }
};

}  // namespace

TEST_F(HeldSessionsTest, KeepsEveryFieldOfARecord) {
  Held held = make(1000);
  held.manualStart = 555;
  held.manualGeneration = 4;
  ASSERT_EQ(heldSessions::append(held), Added::ADDED);

  const auto stored = all();
  ASSERT_EQ(stored.size(), 1u);
  const Held& got = stored[0];
  EXPECT_EQ(got.rawStart, 1000);
  EXPECT_EQ(got.span, 1u);
  EXPECT_EQ(got.generation, 2u);
  EXPECT_EQ(got.rawEnd, 1120);
  EXPECT_EQ(got.seconds, 120u);
  EXPECT_EQ(got.pages, 7);
  EXPECT_EQ(got.startBp, 100);
  EXPECT_EQ(got.endBp, 250);
  EXPECT_EQ(got.manualStart, 555);
  EXPECT_EQ(got.manualGeneration, 4u);
  EXPECT_EQ(got.datedStart, 0);
  EXPECT_EQ(memcmp(got.logDoc, held.logDoc, heldSessions::DOC_BYTES), 0);
  EXPECT_TRUE(got.hasPluginDoc);
  EXPECT_EQ(memcmp(got.pluginDoc, held.pluginDoc, heldSessions::DOC_BYTES), 0);
  EXPECT_STREQ(got.title, "Book 1000");
  EXPECT_STREQ(got.path, "/books/1000.epub");
}

TEST_F(HeldSessionsTest, RoundTripsTheLongestRecord) {
  Held held = make(1000);
  memset(held.title, 'T', heldSessions::MAX_TITLE_BYTES);
  held.title[heldSessions::MAX_TITLE_BYTES] = '\0';
  memset(held.path, 'p', heldSessions::MAX_PATH_BYTES);
  held.path[heldSessions::MAX_PATH_BYTES] = '\0';
  ASSERT_EQ(heldSessions::append(held), Added::ADDED);
  const auto stored = all();
  ASSERT_EQ(stored.size(), 1u);
  EXPECT_EQ(strlen(stored[0].title), heldSessions::MAX_TITLE_BYTES);
  EXPECT_EQ(strlen(stored[0].path), heldSessions::MAX_PATH_BYTES);
}

TEST_F(HeldSessionsTest, CutsATitleOnACharacterBoundary) {
  Held held = make(1000);
  // 40 two-byte characters, then one more that would straddle byte 80.
  std::string title;
  for (int i = 0; i < 40; ++i) title += "\xC3\xA9";
  title += "\xC3\xA9";
  snprintf(held.title, sizeof(held.title), "%s", title.substr(0, 80).c_str());
  held.title[79] = held.title[78];  // a lone lead byte at the end would be a broken character
  held.title[78] = '\xC3';
  held.title[79] = '\xA9';
  held.title[80] = '\xC3';
  ASSERT_EQ(heldSessions::append(held), Added::ADDED);
  const auto stored = all();
  ASSERT_EQ(stored.size(), 1u);
  EXPECT_EQ(strlen(stored[0].title), 80u);
}

TEST_F(HeldSessionsTest, HoldsALongPathAsEmpty) {
  Held held = make(1000);
  memset(held.path, 'p', heldSessions::MAX_PATH_BYTES + 1);
  // No terminator inside the array: the path is longer than a record may carry.
  ASSERT_EQ(heldSessions::append(held), Added::ADDED);
  const auto stored = all();
  ASSERT_EQ(stored.size(), 1u);
  EXPECT_STREQ(stored[0].path, "");
}

TEST_F(HeldSessionsTest, RejectsAStartThatIsZeroOrNegative) {
  EXPECT_EQ(heldSessions::append(make(0)), Added::REJECTED);
  EXPECT_EQ(heldSessions::append(make(-5)), Added::REJECTED);
  EXPECT_FALSE(Storage.exists(heldSessions::PATH));
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(HeldSessionsTest, AStartIsUniquePerSpan) {
  ASSERT_EQ(heldSessions::append(make(1000, 1)), Added::ADDED);
  EXPECT_EQ(heldSessions::append(make(1000, 1)), Added::DUPLICATE);
  EXPECT_EQ(heldSessions::append(make(1000, 2)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 2u);
}

TEST_F(HeldSessionsTest, AMissingFileHoldsNothing) {
  EXPECT_TRUE(heldSessions::forEach([](void*, const Held&) { return false; }, nullptr));
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_TRUE(applyOffset(10, 1));
  EXPECT_FALSE(Storage.exists(heldSessions::PATH));
}

TEST_F(HeldSessionsTest, ReadsStopWhereTheVisitorSaysSo) {
  for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
  int seen = 0;
  EXPECT_TRUE(
      heldSessions::forEach([](void* context, const Held&) { return ++*static_cast<int*>(context) < 2; }, &seen));
  EXPECT_EQ(seen, 2);
}

TEST_F(HeldSessionsTest, ATornTailIsSkippedAndCutOffByTheNextAppend) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_EQ(heldSessions::append(make(200)), Added::ADDED);
  heldBytes().resize(heldBytes().size() - 3);
  EXPECT_EQ(heldSessions::count(), 1u);

  ASSERT_EQ(heldSessions::append(make(300)), Added::ADDED);
  const auto stored = all();
  ASSERT_EQ(stored.size(), 2u);
  EXPECT_EQ(stored[0].rawStart, 100);
  EXPECT_EQ(stored[1].rawStart, 300);
  // Nothing shifted: one more record reads back whole.
  ASSERT_EQ(heldSessions::append(make(400)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 3u);
}

TEST_F(HeldSessionsTest, ALostLengthByteIsATornTail) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  heldBytes().push_back(0x40);  // half of the next record's length
  EXPECT_EQ(heldSessions::count(), 1u);
  ASSERT_EQ(heldSessions::append(make(200)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 2u);
}

TEST_F(HeldSessionsTest, ARecordWithABadCrcInTheMiddleIsSkippedNotCutOff) {
  for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
  const size_t before = heldBytes().size();
  heldBytes()[heldSessions::HEADER_SIZE + 2 + 10] ^= 0xFF;  // inside the first record's payload

  auto stored = all();
  ASSERT_EQ(stored.size(), 2u);
  EXPECT_EQ(stored[0].rawStart, 200);

  ASSERT_EQ(heldSessions::append(make(400)), Added::ADDED);
  EXPECT_GT(heldBytes().size(), before);  // the later records were kept
  stored = all();
  ASSERT_EQ(stored.size(), 3u);
  EXPECT_EQ(stored[2].rawStart, 400);
}

TEST_F(HeldSessionsTest, AnotherVersionIsLeftUntouched) {
  const std::string foreign = std::string("RSHD") + '\x02' + "records of a newer layout";
  fake::add(heldSessions::PATH, foreign);

  EXPECT_EQ(heldSessions::append(make(100)), Added::REJECTED);
  EXPECT_FALSE(heldSessions::forEach([](void*, const Held&) { return true; }, nullptr));
  EXPECT_FALSE(applyOffset(10, 1));
  Dating dating;
  EXPECT_FALSE(heldSessions::commit(dateIt, &dating).ok);
  EXPECT_EQ(dating.calls, 0);
  EXPECT_EQ(fake::contents(heldSessions::PATH), foreign);
  EXPECT_FALSE(Storage.exists(PageSidecar::PATH));
  EXPECT_FALSE(Storage.exists(LOG_PATH));
}

TEST_F(HeldSessionsTest, AFileWithAnotherMagicIsMovedAsideAndTheStoreStartsOver) {
  fake::add(heldSessions::PATH, "not a held sessions file at all");
  EXPECT_TRUE(heldSessions::forEach([](void*, const Held&) { return true; }, nullptr));
  EXPECT_EQ(fake::contents(heldSessions::BAD_PATH), "not a held sessions file at all");
  EXPECT_FALSE(Storage.exists(heldSessions::PATH));

  fake::add(heldSessions::PATH, "garbage again");
  EXPECT_EQ(heldSessions::append(make(100)), Added::ADDED);
  EXPECT_EQ(fake::contents(heldSessions::BAD_PATH), "garbage again");
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(HeldSessionsTest, ADamagedLengthDoesNotHideTheRecordsAfterIt) {
  const std::vector<std::pair<uint8_t, uint8_t>> lengths = {{0xFF, 0xFF}, {0x00, 0x00}, {0x00, 0x02}, {0xF0, 0x7F}};
  for (const auto& damaged : lengths) {
    fake::reset();
    for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
    // The first record's length field.
    heldBytes()[heldSessions::HEADER_SIZE] = damaged.first;
    heldBytes()[heldSessions::HEADER_SIZE + 1] = damaged.second;

    auto stored = all();
    ASSERT_EQ(stored.size(), 2u) << int{damaged.second};
    EXPECT_EQ(stored[0].rawStart, 200);
    EXPECT_EQ(stored[1].rawStart, 300);

    // Nothing after the damage is cut off by an append, and a rewrite keeps it too.
    ASSERT_EQ(heldSessions::append(make(400)), Added::ADDED);
    ASSERT_TRUE(applyOffset(10, 1));
    stored = all();
    ASSERT_EQ(stored.size(), 3u);
    EXPECT_EQ(stored[0].rawStart, 200);
    EXPECT_EQ(stored[1].rawStart, 300);
    EXPECT_EQ(stored[2].rawStart, 400);
  }
}

TEST_F(HeldSessionsTest, ALengthAboveTheLimitDoesNotHideTheRecordsAfterIt) {
  for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
  // A length above the limit on the first record.
  heldBytes()[heldSessions::HEADER_SIZE] = 0x80;
  heldBytes()[heldSessions::HEADER_SIZE + 1] = 0x02;
  ASSERT_EQ(heldSessions::append(make(400)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 3u);
}

TEST_F(HeldSessionsTest, GarbageAfterTheLastRecordIsCutOffAndCostsNothingElse) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  const size_t whole = heldBytes().size();
  for (int i = 0; i < 900; ++i) heldBytes().push_back(static_cast<uint8_t>(i * 7 + 3));
  EXPECT_EQ(heldSessions::count(), 1u);
  ASSERT_EQ(heldSessions::append(make(200)), Added::ADDED);
  EXPECT_LT(heldBytes().size(), whole + 700);
  EXPECT_EQ(heldSessions::count(), 2u);
}

TEST_F(HeldSessionsTest, ABackupBesideTheFileIsDroppedOnTheNextCall) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  // A cut after the second move of replaceFile: the new file is in place and the old one is still there.
  fake::add(heldSessions::BACKUP_PATH, "an older copy");
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_FALSE(Storage.exists(heldSessions::BACKUP_PATH));
}

TEST_F(HeldSessionsTest, AppendFailsRatherThanHideRecordsThatOnlyTheBackupHolds) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  fake::files[heldSessions::BACKUP_PATH] = fake::files[heldSessions::PATH];
  fake::files.erase(heldSessions::PATH);
  fake::cutAfter = 0;  // the rename that takes the backup back fails
  EXPECT_EQ(heldSessions::append(make(200)), Added::FAILED);
  EXPECT_FALSE(Storage.exists(heldSessions::PATH));
  fake::resetCut();
  EXPECT_EQ(heldSessions::count(), 1u);  // the backup still holds the record
  EXPECT_EQ(heldSessions::append(make(200)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 2u);
}

TEST_F(HeldSessionsTest, OlderFirmwareNeverSeesTheFile) {
  // Firmware that predates the file, or has the feature off, reads only the sidecar and the log by
  // their own names. Holding sessions changes neither, and the held file has a name of its own.
  fake::add(PageSidecar::PATH, std::string(1, '\x01'));
  fake::add(LOG_PATH, "");
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_EQ(heldSessions::append(make(200)), Added::ADDED);

  EXPECT_EQ(fake::contents(PageSidecar::PATH), std::string(1, '\x01'));
  EXPECT_EQ(fake::contents(LOG_PATH), "");
  EXPECT_TRUE(logSessions().empty());
  uint16_t pages = 0;
  EXPECT_FALSE(PageSidecar::find(OFFSET_A + 100, pages));
  EXPECT_STREQ(heldSessions::PATH, "/.crosspoint/reading_held_v1.bin");
}

TEST_F(HeldSessionsTest, AHeaderCutShortIsStartedOver) {
  fake::add(heldSessions::PATH, "RS");
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 1u);
}

TEST_F(HeldSessionsTest, TakesTheBackupBackAfterACutInsideReplaceFile) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  // The cut fell between the two moves: only the .bak holds the records.
  fake::files[std::string(heldSessions::PATH) + ".bak"] = fake::files[heldSessions::PATH];
  fake::files.erase(heldSessions::PATH);
  EXPECT_EQ(heldSessions::count(), 1u);
  ASSERT_EQ(heldSessions::append(make(200)), Added::ADDED);
  EXPECT_EQ(heldSessions::count(), 2u);
  EXPECT_FALSE(Storage.exists(heldSessions::BACKUP_PATH));
}

TEST_F(HeldSessionsTest, SetsTheManualStartOnEveryUndatedRecordInOneRewrite) {
  for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
  fake::resetCut();
  ASSERT_TRUE(applyOffset(5000, 3));
  EXPECT_EQ(fake::replaces, 1);

  const auto stored = all();
  ASSERT_EQ(stored.size(), 3u);
  for (const Held& held : stored) {
    EXPECT_EQ(held.manualStart, held.rawStart + 5000);
    EXPECT_EQ(held.manualGeneration, 3u);
    EXPECT_EQ(held.datedStart, 0);  // the dated start stays separate
  }
}

TEST_F(HeldSessionsTest, TheManualStartSurvivesARestartAndIsReplacedByTheNextOffset) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_TRUE(applyOffset(5000, 3));
  // A restart keeps the card as it is: read it again from a clean state of the module.
  EXPECT_EQ(all()[0].manualStart, 5100);
  ASSERT_TRUE(applyOffset(-60, 4));
  EXPECT_EQ(all()[0].manualStart, 40);
  EXPECT_EQ(all()[0].manualGeneration, 4u);
  ASSERT_TRUE(applyOffset(-500, 5));
  EXPECT_EQ(all()[0].manualStart, 0);  // never a start before 1
}

TEST_F(HeldSessionsTest, TheSameManualOffsetRewritesNothing) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_TRUE(applyOffset(5000, 3));
  fake::resetCut();
  ASSERT_TRUE(applyOffset(5000, 3));
  EXPECT_EQ(fake::replaces, 0);
}

TEST_F(HeldSessionsTest, ADatedRecordKeepsItsManualStartUnset) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_EQ(heldSessions::append(make(200)), Added::ADDED);
  // Date the first record only, and fail the sidecar write that follows: it stays held, dated.
  Dating dating;
  dating.only = 100;
  fake::failWrite = 3;  // the mark rewrite writes a header and two records
  EXPECT_FALSE(heldSessions::commit(dateIt, &dating).ok);
  fake::failWrite = -1;
  ASSERT_EQ(all().size(), 2u);
  ASSERT_EQ(all()[0].datedStart, OFFSET_A + 100);

  ASSERT_TRUE(applyOffset(5000, 1));
  const auto stored = all();
  EXPECT_EQ(stored[0].manualStart, 0);
  EXPECT_EQ(stored[1].manualStart, 5200);
}

TEST_F(HeldSessionsTest, AManualOffsetPassLeavesEveryRecordOldOrNewAtAnyCut) {
  auto setup = [] {
    fake::reset();
    fake::resetCut();
    for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
    fake::resetCut();
  };
  setup();
  ASSERT_TRUE(applyOffset(5000, 2));
  const int total = fake::mutations;
  ASSERT_GT(total, 0);

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= total; ++cut) {
      setup();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      applyOffset(5000, 2);
      fake::resetCut();  // the restart

      const auto stored = all();
      ASSERT_EQ(stored.size(), 3u) << "cut " << cut << " half " << half;
      const bool allNew = stored[0].manualStart != 0;
      for (const Held& held : stored) {
        EXPECT_EQ(held.manualStart != 0, allNew) << "cut " << cut << " half " << half;
        if (allNew) EXPECT_EQ(held.manualStart, held.rawStart + 5000);
      }
      // The next pass finishes the job.
      ASSERT_TRUE(applyOffset(5000, 2));
      for (const Held& held : all()) EXPECT_EQ(held.manualStart, held.rawStart + 5000);
    }
  }
}

TEST_F(HeldSessionsTest, CommitPublishesTheSidecarLineAndTheLogLineAndClearsTheFile) {
  ASSERT_EQ(heldSessions::append(make(100, 1, 7)), Added::ADDED);
  ASSERT_EQ(heldSessions::append(make(200, 1, 9)), Added::ADDED);
  fake::resetCut();

  Dating dating;
  const auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_FALSE(result.more);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(fake::replaces, 2);  // one mark rewrite and one clear rewrite for the batch
  EXPECT_EQ(heldSessions::count(), 0u);

  uint16_t pages = 0;
  ASSERT_TRUE(PageSidecar::find(OFFSET_A + 100, pages));
  EXPECT_EQ(pages, 7);
  ASSERT_TRUE(PageSidecar::find(OFFSET_A + 200, pages));
  EXPECT_EQ(pages, 9);

  const auto sessions = logSessions();
  ASSERT_EQ(sessions.size(), 2u);
  EXPECT_EQ(sessions[0].start, OFFSET_A + 100);
  EXPECT_STREQ(sessions[0].doc, "00000000000000000000000000000064");
  EXPECT_EQ(sessions[0].seconds, 120u);
  EXPECT_EQ(sessions[0].fromBp, 100);
  EXPECT_EQ(sessions[0].toBp, 250);
  EXPECT_FALSE(sessions[0].fromChip);
  EXPECT_STREQ(sessions[0].title, "Book 100");
  EXPECT_EQ(sessions[1].start, OFFSET_A + 200);
}

TEST_F(HeldSessionsTest, CommitLeavesARecordTheDatingEngineDeclines) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  Dating dating;
  dating.accept = false;
  auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_FALSE(Storage.exists(PageSidecar::PATH));
  EXPECT_FALSE(Storage.exists(LOG_PATH));

  dating.accept = true;
  result = heldSessions::commit(dateIt, &dating);
  EXPECT_EQ(result.published, 1u);
}

TEST_F(HeldSessionsTest, CommitLeavesARecordDatedOutsideTheLogsRange) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  Dating dating;
  dating.offset = -50;  // 1999 and earlier: the log would never upload it
  auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_EQ(result.published, 0u);
  dating.offset = 4294967295LL;  // past what the sidecar stores
  result = heldSessions::commit(dateIt, &dating);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_TRUE(logSessions().empty());
}

TEST_F(HeldSessionsTest, CommitTakesAFullBatchPerCallAndSaysThereIsMore) {
  for (int i = 1; i <= 40; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
  fake::resetCut();
  Dating dating;

  auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_TRUE(result.more);
  EXPECT_EQ(result.published, heldSessions::MAX_BATCH);
  EXPECT_EQ(fake::replaces, 2);  // never one replaceFile per session
  EXPECT_EQ(heldSessions::count(), 8u);

  result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_FALSE(result.more);
  EXPECT_EQ(result.published, 8u);
  EXPECT_EQ(heldSessions::count(), 0u);
  EXPECT_EQ(logSessions().size(), 40u);
  EXPECT_EQ(sidecarRecords(), 40u);
}

TEST_F(HeldSessionsTest, CommitWithNothingHeldTouchesNothing) {
  Dating dating;
  auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 0u);
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_EQ(heldSessions::commit(dateIt, &dating).published, 1u);
  fake::resetCut();
  result = heldSessions::commit(dateIt, &dating);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(fake::replaces, 0);
}

TEST_F(HeldSessionsTest, CommitFindsALogLineAlreadyThereByItsStartAndAddsNoSecond) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  // A first try wrote the log line and was cut before it cleared the record.
  ASSERT_TRUE(PageSidecar::append(OFFSET_A + 100, 7));
  ASSERT_TRUE(readingSessionLog::append("00000000000000000000000000000064", "/books/100.epub", "Book 100",
                                        OFFSET_A + 100, false, 120, 100, 250));
  Dating dating;
  const auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(logSessions().size(), 1u);
  EXPECT_EQ(sidecarRecords(), 1u);
  EXPECT_EQ(heldSessions::count(), 0u);
}

TEST_F(HeldSessionsTest, ALogLineWithTheSameStartButAnotherBookDoesNotHideTheSession) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_TRUE(readingSessionLog::append("ffffffffffffffffffffffffffffffff", "/books/other.epub", "Other",
                                        OFFSET_A + 100, false, 60, 0, 10));
  Dating dating;
  EXPECT_EQ(heldSessions::commit(dateIt, &dating).published, 1u);
  EXPECT_EQ(logSessions().size(), 2u);
}

TEST_F(HeldSessionsTest, ARetryKeepsTheStartTheFirstTryChose) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  // The first try dates and marks the record, then its sidecar write fails.
  Dating first;
  fake::failWrite = 2;  // the mark rewrite writes a header and one record
  EXPECT_FALSE(heldSessions::commit(dateIt, &first).ok);
  fake::failWrite = -1;
  ASSERT_EQ(heldSessions::count(), 1u);

  Dating second;
  second.offset = OFFSET_B;  // a later step
  const auto result = heldSessions::commit(dateIt, &second);
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(second.calls, 0);  // never asked again: the record was dated already
  const auto sessions = logSessions();
  ASSERT_EQ(sessions.size(), 1u);
  EXPECT_EQ(sessions[0].start, OFFSET_A + 100);
  uint16_t pages = 0;
  EXPECT_TRUE(PageSidecar::find(OFFSET_A + 100, pages));
  EXPECT_FALSE(PageSidecar::find(OFFSET_B + 100, pages));
}

TEST_F(HeldSessionsTest, CommitStopsWhenTheLogCannotBeReadAndAppendsNothing) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_TRUE(readingSessionLog::append("00000000000000000000000000000064", "/books/100.epub", "Book 100",
                                        OFFSET_A + 100, false, 120, 100, 250));
  const std::string log = fake::contents(LOG_PATH);
  fake::failLogReadAfter = 1;  // the read that checks the last byte works, the scan fails
  Dating dating;
  const auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ(result.published, 0u);
  EXPECT_EQ(fake::contents(LOG_PATH), log);
  EXPECT_FALSE(Storage.exists(PageSidecar::PATH));

  fake::failLogReadAfter = -1;
  EXPECT_EQ(heldSessions::commit(dateIt, &dating).published, 1u);
  EXPECT_EQ(logSessions().size(), 1u);
}

TEST_F(HeldSessionsTest, CommitFindsALogLineThatWasWrittenWholeButForItsNewline) {
  ASSERT_EQ(heldSessions::append(make(100)), Added::ADDED);
  ASSERT_TRUE(readingSessionLog::append("00000000000000000000000000000064", "/books/100.epub", "Book 100",
                                        OFFSET_A + 100, false, 120, 100, 250));
  fake::files[LOG_PATH]->bytes.pop_back();  // the cut came just before the newline
  ASSERT_TRUE(logSessions().empty());
  Dating dating;
  EXPECT_EQ(heldSessions::commit(dateIt, &dating).published, 1u);
  EXPECT_EQ(logSessions().size(), 1u);
}

TEST_F(HeldSessionsTest, ARecordThatCannotBePublishedDoesNotHoldUpTheOnesAfterIt) {
  for (int i = 1; i <= 3; ++i) ASSERT_EQ(heldSessions::append(make(i * 100)), Added::ADDED);
  fake::failLogWrites = 1;  // the first record's log line fails
  Dating dating;
  auto result = heldSessions::commit(dateIt, &dating);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ(result.published, 2u);
  EXPECT_EQ(heldSessions::count(), 1u);
  EXPECT_EQ(all()[0].rawStart, 100);

  result = heldSessions::commit(dateIt, &dating);
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(result.published, 1u);
  EXPECT_EQ(logSessions().size(), 3u);
  EXPECT_EQ(sidecarRecords(), 3u);
}

TEST_F(HeldSessionsTest, AnyCutDuringACommitLeavesOneSidecarLineAndOneLogLinePerSession) {
  auto setup = [] {
    fake::reset();
    fake::resetCut();
    for (int i = 1; i <= 3; ++i)
      ASSERT_EQ(heldSessions::append(make(i * 100, 1, static_cast<uint16_t>(i))), Added::ADDED);
    fake::resetCut();
  };
  setup();
  Dating clean;
  ASSERT_EQ(heldSessions::commit(dateIt, &clean).published, 3u);
  const int total = fake::mutations;
  ASSERT_GT(total, 10);

  for (const bool half : {false, true}) {
    for (int cut = 0; cut <= total; ++cut) {
      setup();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      Dating first;
      heldSessions::commit(dateIt, &first);
      fake::resetCut();  // the restart; the next sync dates with a later step

      Dating second;
      second.offset = OFFSET_B;
      for (int pass = 0; pass < 4; ++pass) {
        const auto result = heldSessions::commit(dateIt, &second);
        ASSERT_TRUE(result.ok) << "cut " << cut << " half " << half;
        if (!result.more) break;
      }

      const std::string where = "cut " + std::to_string(cut) + (half ? " half" : "");
      EXPECT_EQ(heldSessions::count(), 0u) << where;
      const auto sessions = logSessions();
      ASSERT_EQ(sessions.size(), 3u) << where;
      EXPECT_EQ(sidecarRecords(), 3u) << where;
      for (int i = 1; i <= 3; ++i) {
        // Each session is in the log once, dated by one step, and the sidecar agrees.
        int found = 0;
        for (const auto& session : sessions) {
          const bool byFirst = session.start == OFFSET_A + i * 100;
          const bool bySecond = session.start == OFFSET_B + i * 100;
          if (!byFirst && !bySecond) continue;
          ++found;
          uint16_t pages = 0;
          EXPECT_TRUE(PageSidecar::find(session.start, pages)) << where;
          EXPECT_EQ(pages, i) << where;
        }
        EXPECT_EQ(found, 1) << where << " session " << i;
      }
    }
  }
}
