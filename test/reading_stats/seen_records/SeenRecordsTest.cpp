#include <HalStorage.h>
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "SeenRecords.h"
#include "readingstats/time/ClockPolicy.h"

namespace sr = seenRecords;
using sr::Match;
using sr::Record;

namespace {

const char* const DOC_A = "0123456789abcdef0123456789abcdef";
const char* const DOC_B = "fedcba9876543210fedcba9876543210";
const char* const POSITION = "/body/DocFragment[3]/body/p[2]";
const char* const OTHER_POSITION = "/body/DocFragment[3]/body/p[3]";
constexpr int64_t TS = 1780000000;

std::string bytes(std::initializer_list<uint8_t> values) { return std::string(values.begin(), values.end()); }

// The header of a file with the given version and count, little-endian count.
std::string header(const uint8_t version, const uint32_t count) {
  std::string out(sr::HEADER_SIZE, '\0');
  out[0] = static_cast<char>(version);
  for (size_t i = 0; i < 4; i++) out[4 + i] = static_cast<char>(count >> (8 * i));
  return out;
}

// A 32-hex-digit document id for a book index.
std::string docHex(const int index) {
  char hex[33];
  snprintf(hex, sizeof(hex), "%032x", index);
  return hex;
}

constexpr size_t fileSize(const size_t books) { return sr::HEADER_SIZE + books * sr::RECORD_SIZE; }

// Stores both books, as a first sync of each would.
void seed(const Record& a, const Record& b) {
  EXPECT_TRUE(sr::remember(DOC_A, a));
  EXPECT_TRUE(sr::remember(DOC_B, b));
}

class SeenRecordsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::resetCut();
    fake::keepsClock = true;
  }

  void TearDown() override {
    fake::keepsClock = false;
    fake::resetCut();
    fake::reset();
  }
};

TEST_F(SeenRecordsTest, MatchesOnlyTheRecordRemembered) {
  const Record first = sr::make(POSITION, 0.5f, TS);
  EXPECT_EQ(sr::match(DOC_A, first), Match::NONE);

  ASSERT_TRUE(sr::remember(DOC_A, first));
  EXPECT_EQ(sr::match(DOC_A, first), Match::SAME);
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.5f, TS + 1)), Match::DIFFERENT);
  EXPECT_EQ(sr::match(DOC_A, sr::make(OTHER_POSITION, 0.5f, TS)), Match::DIFFERENT);
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.5002f, TS)), Match::DIFFERENT);
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.50005f, TS)), Match::SAME);
  EXPECT_EQ(sr::match(DOC_B, first), Match::NONE);
}

TEST_F(SeenRecordsTest, ZeroTimestampOnEitherSideLeavesThePositionToDecide) {
  EXPECT_TRUE(sr::same(sr::make(POSITION, 0.5f, 0), sr::make(POSITION, 0.5f, TS)));
  EXPECT_FALSE(sr::same(sr::make(POSITION, 0.5f, 0), sr::make(OTHER_POSITION, 0.5f, TS)));

  ASSERT_TRUE(sr::remember(DOC_A, sr::make(POSITION, 0.5f, 0)));
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.5f, TS)), Match::SAME);
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.5f, 0)), Match::SAME);
  EXPECT_EQ(sr::match(DOC_A, sr::make(OTHER_POSITION, 0.5f, TS)), Match::DIFFERENT);

  ASSERT_TRUE(sr::remember(DOC_B, sr::make(POSITION, 0.5f, TS)));
  EXPECT_EQ(sr::match(DOC_B, sr::make(POSITION, 0.5f, 0)), Match::SAME);
}

TEST_F(SeenRecordsTest, EpubXPathFormsWithAndWithoutBodyOneAreOneRecord) {
  const Record fullForm = sr::make("/body[1]/DocFragment[3]/body[1]/p[2]", 0.5f, TS);
  const Record shortForm = sr::make("/body/DocFragment[3]/body/p[2]", 0.5f, TS);
  EXPECT_EQ(fullForm.position, shortForm.position);
  EXPECT_TRUE(sr::same(fullForm, shortForm));

  ASSERT_TRUE(sr::remember(DOC_A, fullForm));
  EXPECT_EQ(sr::match(DOC_A, shortForm), Match::SAME);
}

TEST_F(SeenRecordsTest, WritesTheDocumentedLayoutByteByByte) {
  // Book A: negative timestamp, percentage 500000 millionths.
  ASSERT_TRUE(sr::remember(DOC_A, Record{-2, 0x11223344u, 500000u}));
  const std::string firstRecord = bytes({0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,  //
                                         0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,  //
                                         0xfe, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,  //
                                         0x44, 0x33, 0x22, 0x11,                          //
                                         0x20, 0xa1, 0x07, 0x00});
  EXPECT_EQ(fake::contents(sr::PATH), bytes({0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00}) + firstRecord);
  EXPECT_EQ(fake::files.count(sr::TEMP_PATH), 0u);

  // Book B: large timestamp, appended after A.
  ASSERT_TRUE(sr::remember(DOC_B, Record{0x0123456789ABCDEFLL, 0xAABBCCDDu, 1u}));
  const std::string secondRecord = bytes({0xfe, 0xdc, 0xba, 0x98, 0x76, 0x54, 0x32, 0x10,  //
                                          0xfe, 0xdc, 0xba, 0x98, 0x76, 0x54, 0x32, 0x10,  //
                                          0xef, 0xcd, 0xab, 0x89, 0x67, 0x45, 0x23, 0x01,  //
                                          0xdd, 0xcc, 0xbb, 0xaa,                          //
                                          0x01, 0x00, 0x00, 0x00});
  EXPECT_EQ(fake::contents(sr::PATH),
            bytes({0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00}) + firstRecord + secondRecord);
}

TEST_F(SeenRecordsTest, TwoBooksKeepTheirRecordsAndRememberingOneReplacesOnlyIt) {
  const Record a = sr::make(POSITION, 0.25f, TS);
  const Record b = sr::make("/body/DocFragment[4]/body/p[1]", 0.75f, TS + 100);
  seed(a, b);

  const Record aNew = sr::make(POSITION, 0.3f, TS + 200);
  ASSERT_TRUE(sr::remember(DOC_A, aNew));
  EXPECT_EQ(sr::match(DOC_A, aNew), Match::SAME);
  EXPECT_EQ(sr::match(DOC_A, a), Match::DIFFERENT);
  EXPECT_EQ(sr::match(DOC_B, b), Match::SAME);
  EXPECT_EQ(fake::contents(sr::PATH).size(), fileSize(2));

  // The same record again writes nothing.
  const std::string before = fake::contents(sr::PATH);
  const int mutations = fake::mutations;
  EXPECT_TRUE(sr::remember(DOC_B, b));
  EXPECT_EQ(fake::mutations, mutations);
  EXPECT_EQ(fake::contents(sr::PATH), before);
}

TEST_F(SeenRecordsTest, UnusableFileReadsAsNoneAndTheNextRememberStartsOver) {
  // A valid-looking entry for book A, so a file that is read would match.
  const std::string entry = bytes({0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,  //
                                   0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef}) +
                            std::string(16, '\0');
  const Record rec = sr::make(POSITION, 0.5f, 0);
  const struct {
    const char* name;
    std::string bytes;
  } cases[] = {
      {"unknown version", header(2, 1) + entry},
      {"wrong size", header(1, 1) + entry.substr(0, 20)},
      {"count does not fit the size", header(1, 2) + entry},
      {"count above MAX_BOOKS", header(1, 257) + std::string(257 * sr::RECORD_SIZE, '\0')},
      {"short header", bytes({0x01, 0x00, 0x00, 0x00, 0x01})},
  };

  for (const auto& test : cases) {
    SCOPED_TRACE(test.name);
    fake::reset();
    fake::add(sr::PATH, test.bytes);
    EXPECT_EQ(sr::match(DOC_A, rec), Match::NONE);

    ASSERT_TRUE(sr::remember(DOC_A, rec));
    EXPECT_EQ(fake::contents(sr::PATH).size(), fileSize(1));
    EXPECT_EQ(fake::contents(sr::PATH).substr(0, sr::HEADER_SIZE), header(sr::VERSION, 1));
    EXPECT_EQ(sr::match(DOC_A, rec), Match::SAME);
  }
}

TEST_F(SeenRecordsTest, KeepsAtMostMaxBooksAndDropsTheOldest) {
  for (int i = 0; i < 256; i++) ASSERT_TRUE(sr::remember(docHex(i).c_str(), sr::make(POSITION, 0.5f, TS + i)));
  ASSERT_EQ(fake::contents(sr::PATH).size(), fileSize(256));

  ASSERT_TRUE(sr::remember(docHex(256).c_str(), sr::make(POSITION, 0.5f, TS + 256)));
  EXPECT_EQ(fake::contents(sr::PATH).size(), fileSize(256));
  EXPECT_EQ(fake::contents(sr::PATH).substr(4, 4), bytes({0x00, 0x01, 0x00, 0x00}));

  EXPECT_EQ(sr::match(docHex(0), sr::make(POSITION, 0.5f, TS)), Match::NONE);
  EXPECT_EQ(sr::match(docHex(1), sr::make(POSITION, 0.5f, TS + 1)), Match::SAME);
  EXPECT_EQ(sr::match(docHex(255), sr::make(POSITION, 0.5f, TS + 255)), Match::SAME);
  EXPECT_EQ(sr::match(docHex(256), sr::make(POSITION, 0.5f, TS + 256)), Match::SAME);
}

TEST_F(SeenRecordsTest, RememberingAnOldBookProtectsItFromTheDrop) {
  for (int i = 0; i < 256; i++) ASSERT_TRUE(sr::remember(docHex(i).c_str(), sr::make(POSITION, 0.5f, TS + i)));

  // Book 0 is the oldest; a changed record moves it to the newest place.
  const Record protectedNew = sr::make(POSITION, 0.6f, TS + 1000);
  ASSERT_TRUE(sr::remember(docHex(0).c_str(), protectedNew));
  ASSERT_TRUE(sr::remember(docHex(256).c_str(), sr::make(POSITION, 0.5f, TS + 256)));

  EXPECT_EQ(fake::contents(sr::PATH).size(), fileSize(256));
  EXPECT_EQ(sr::match(docHex(0), protectedNew), Match::SAME);
  EXPECT_EQ(sr::match(docHex(1), sr::make(POSITION, 0.5f, TS + 1)), Match::NONE);
  EXPECT_EQ(sr::match(docHex(2), sr::make(POSITION, 0.5f, TS + 2)), Match::SAME);
}

TEST_F(SeenRecordsTest, PowerCutAtEveryMutationLeavesEachBookOldOrNew) {
  const Record oldA = sr::make(POSITION, 0.25f, TS);
  const Record b = sr::make("/body/DocFragment[4]/body/p[1]", 0.75f, TS + 100);
  const Record newA = sr::make(POSITION, 0.3f, TS + 200);

  // The update of book A alone, counted once.
  seed(oldA, b);
  fake::resetCut();
  ASSERT_TRUE(sr::remember(DOC_A, newA));
  const int mutationCount = fake::mutations;
  ASSERT_GT(mutationCount, 0);

  for (const bool half : {false, true}) {
    int backupOnly = 0;
    for (int cut = 0; cut < mutationCount; cut++) {
      SCOPED_TRACE(::testing::Message() << "cut after " << cut << (half ? " (half write)" : ""));
      fake::reset();
      seed(oldA, b);
      fake::resetCut();
      fake::cutAfter = cut;
      fake::cutHalf = half;
      sr::remember(DOC_A, newA);  // the result depends on where the cut lands
      fake::resetCut();

      if (fake::files.count(sr::PATH) == 0 && fake::files.count(sr::BACKUP_PATH) != 0) backupOnly++;
      const bool oldFound = sr::match(DOC_A, oldA) == Match::SAME;
      const bool newFound = sr::match(DOC_A, newA) == Match::SAME;
      EXPECT_NE(oldFound, newFound);
      EXPECT_EQ(sr::match(DOC_B, b), Match::SAME);

      EXPECT_TRUE(sr::remember(DOC_A, newA));
      EXPECT_EQ(sr::match(DOC_A, newA), Match::SAME);
      EXPECT_EQ(sr::match(DOC_B, b), Match::SAME);
    }
    EXPECT_GT(backupOnly, 0) << "no cut left only the .bak file";
  }
}

TEST_F(SeenRecordsTest, FailedWriteReturnsFalseAndKeepsTheOldFile) {
  const Record oldA = sr::make(POSITION, 0.25f, TS);
  const Record b = sr::make("/body/DocFragment[4]/body/p[1]", 0.75f, TS + 100);
  seed(oldA, b);
  const std::string before = fake::contents(sr::PATH);

  // The update writes the header, the other book's record, then the new record: fail each in turn.
  for (int failAt = 0; failAt < 3; failAt++) {
    SCOPED_TRACE(failAt);
    fake::failWrite = failAt;
    EXPECT_FALSE(sr::remember(DOC_A, sr::make(POSITION, 0.3f, TS + 200)));
    fake::failWrite = -1;
    EXPECT_EQ(fake::contents(sr::PATH), before);
    EXPECT_EQ(fake::files.count(sr::TEMP_PATH), 0u);
  }
  EXPECT_EQ(sr::match(DOC_A, oldA), Match::SAME);
}

TEST_F(SeenRecordsTest, ClockPolicyOffReadsAndWritesNothing) {
  ASSERT_TRUE(sr::remember(DOC_A, sr::make(POSITION, 0.5f, TS)));
  const std::string before = fake::contents(sr::PATH);

  fake::keepsClock = false;
  fake::resetCut();
  EXPECT_FALSE(sr::remember(DOC_B, sr::make(POSITION, 0.5f, TS)));
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(fake::contents(sr::PATH), before);
  EXPECT_EQ(fake::files.count(sr::TEMP_PATH), 0u);
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.5f, TS)), Match::NONE);
}

TEST_F(SeenRecordsTest, ClockPolicyOffCreatesNoFile) {
  fake::keepsClock = false;
  EXPECT_FALSE(sr::remember(DOC_A, sr::make(POSITION, 0.5f, TS)));
  EXPECT_TRUE(fake::files.empty());
}

TEST_F(SeenRecordsTest, RejectsADocumentIdThatIsNotThirtyTwoHexDigits) {
  const Record rec = sr::make(POSITION, 0.5f, TS);
  ASSERT_TRUE(sr::remember(DOC_A, rec));
  const std::string stored = fake::contents(sr::PATH);

  for (const char* id : {"", "0123", "0123456789abcdef0123456789abcde", "0123456789abcdef0123456789abcdef0",
                         "0123456789abcdef0123456789abcdeg"}) {
    SCOPED_TRACE(id);
    EXPECT_FALSE(sr::remember(id, rec));
    EXPECT_EQ(sr::match(id, rec), Match::NONE);
  }
  EXPECT_EQ(fake::contents(sr::PATH), stored);
}

TEST_F(SeenRecordsTest, NonFinitePercentageReadsAsZero) {
  const Record notANumber = sr::make(POSITION, NAN, TS);
  const Record infinite = sr::make(POSITION, INFINITY, TS);
  EXPECT_EQ(notANumber.percentage, 0u);
  EXPECT_EQ(infinite.percentage, 0u);

  ASSERT_TRUE(sr::remember(DOC_A, notANumber));
  EXPECT_EQ(sr::match(DOC_A, notANumber), Match::SAME);
  EXPECT_EQ(sr::match(DOC_A, sr::make(POSITION, 0.0f, TS)), Match::SAME);
}

}  // namespace
