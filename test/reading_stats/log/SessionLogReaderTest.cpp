#include <FakeState.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "SessionLogReader.h"
#include "sync/ReadingSessionLog.h"

namespace {
const std::string DOC_ID = "0123456789abcdef0123456789abcdef";
const std::string LOG = SessionLogReader::LOG_PATH;

std::string line(const std::string& fields) { return "{\"doc\":\"" + DOC_ID + "\"," + fields + "}\n"; }
std::string good(const int64_t start = 1800000000, const int secs = 600) {
  return line("\"start\":" + std::to_string(start) + ",\"secs\":" + std::to_string(secs));
}

class SessionLogReaderTest : public ::testing::Test {
 protected:
  void SetUp() override { fake::resetAll(); }

  static std::vector<SessionLogReader::Session> readAll(SessionLogReader& reader) {
    std::vector<SessionLogReader::Session> all;
    SessionLogReader::Session s;
    while (reader.next(s)) all.push_back(s);
    return all;
  }
};

TEST_F(SessionLogReaderTest, ReadsLinesWrittenByAppend) {
  ASSERT_TRUE(readingSessionLog::append(DOC_ID, "/b.epub", "Book", 1800000000, true, 600, 1200, 1500));
  ASSERT_TRUE(readingSessionLog::append(DOC_ID, "/b.epub", "Other", 1800001000, false, 90, 0, 10000));
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  const auto all = readAll(reader);
  ASSERT_EQ(all.size(), 2u);
  EXPECT_STREQ(all[0].doc, DOC_ID.c_str());
  EXPECT_EQ(all[0].start, 1800000000);
  EXPECT_EQ(all[0].seconds, 600u);
  EXPECT_EQ(all[0].fromBp, 1200);
  EXPECT_EQ(all[0].toBp, 1500);
  EXPECT_STREQ(all[0].title, "Book");
  EXPECT_TRUE(all[0].fromChip);
  EXPECT_FALSE(all[1].fromChip);
  EXPECT_STREQ(all[1].title, "Other");
  EXPECT_EQ(all[1].toBp, 10000);
  EXPECT_EQ(reader.skippedLines(), 0u);
}

TEST_F(SessionLogReaderTest, MissingLogIsEmpty) {
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  SessionLogReader::Session s;
  EXPECT_FALSE(reader.next(s));
  EXPECT_EQ(reader.logSize(), 0u);
  EXPECT_FALSE(reader.restarted());
}

TEST_F(SessionLogReaderTest, SkipsBadLines) {
  std::string log = good(1800000000, 10);
  log += "not json\n";
  log += "{\"doc\":\"" + std::string(31, 'a') + "\",\"start\":1800000000,\"secs\":5}\n";
  log += "{\"doc\":\"" + std::string(31, 'a') + "g\",\"start\":1800000000,\"secs\":5}\n";
  log += line("\"secs\":5");
  log += line("\"start\":1800000000,\"secs\":\"5\"");
  log += line("\"start\":1800000000,\"secs\":5,\"from\":10001");
  log += "\n";
  log += good(1800000100, 20);
  fake::add(LOG, log);
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  const auto all = readAll(reader);
  ASSERT_EQ(all.size(), 2u);
  EXPECT_EQ(all[0].seconds, 10u);
  EXPECT_EQ(all[1].seconds, 20u);
  EXPECT_EQ(reader.skippedLines(), 7u);
  EXPECT_EQ(reader.offset(), log.size());
  EXPECT_EQ(reader.logSize(), log.size());
}

TEST_F(SessionLogReaderTest, LinesMustBeShorterThanMaxLine) {
  const std::string head = "{\"doc\":\"" + DOC_ID + "\",\"start\":1800000000,\"secs\":5,\"title\":\"";
  const std::string tail = "\"}";
  auto padded = [&](const size_t total) { return head + std::string(total - head.size() - tail.size(), 'x') + tail; };
  // Same limit as upload(): the longest line it reads is MAX_LINE - 1 bytes.
  const std::string exact = padded(SessionLogReader::MAX_LINE - 1);
  ASSERT_EQ(exact.size(), SessionLogReader::MAX_LINE - 1);
  const std::string tooLong = padded(SessionLogReader::MAX_LINE);
  const std::string huge = padded(2000);
  fake::add(LOG, tooLong + "\n" + huge + "\n" + exact + "\n" + good(1800000100, 7));
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  const auto all = readAll(reader);
  ASSERT_EQ(all.size(), 2u);
  EXPECT_EQ(all[0].seconds, 5u);
  EXPECT_EQ(all[1].seconds, 7u);
  EXPECT_EQ(reader.skippedLines(), 2u);
}

TEST_F(SessionLogReaderTest, UnfinishedLastLineWaits) {
  const std::string first = good(1800000000, 10);
  std::string unfinished = good(1800000100, 20);
  unfinished.pop_back();
  fake::add(LOG, first + unfinished);
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  EXPECT_EQ(readAll(reader).size(), 1u);
  EXPECT_EQ(reader.offset(), first.size());
  EXPECT_EQ(reader.skippedLines(), 0u);
  reader.close();

  fake::add(LOG, first + unfinished + "\n");
  ASSERT_TRUE(reader.open(first.size()));
  const auto rest = readAll(reader);
  ASSERT_EQ(rest.size(), 1u);
  EXPECT_EQ(rest[0].seconds, 20u);
}

TEST_F(SessionLogReaderTest, ResumesFromOffset) {
  fake::add(LOG, good(1800000000, 10) + good(1800000100, 20) + good(1800000200, 30));
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  SessionLogReader::Session s;
  ASSERT_TRUE(reader.next(s));
  const size_t offset = reader.offset();
  reader.close();
  EXPECT_EQ(reader.offset(), offset);  // readable after close
  ASSERT_TRUE(reader.open(offset));
  const auto rest = readAll(reader);
  ASSERT_EQ(rest.size(), 2u);
  EXPECT_EQ(rest[0].seconds, 20u);
  EXPECT_EQ(rest[1].seconds, 30u);
  EXPECT_FALSE(reader.restarted());
}

TEST_F(SessionLogReaderTest, ShrunkLogRestartsAtZero) {
  const std::string log = good(1800000000, 10) + good(1800000100, 20);
  fake::add(LOG, log);
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(log.size() + 1));
  EXPECT_TRUE(reader.restarted());
  EXPECT_EQ(readAll(reader).size(), 2u);
  reader.close();

  ASSERT_TRUE(reader.open(log.size()));
  EXPECT_FALSE(reader.restarted());
  EXPECT_TRUE(readAll(reader).empty());
}

TEST_F(SessionLogReaderTest, EarlyStartsAreReturnedUndated) {
  fake::add(LOG, good(0) + good(946684799) + good(946684800));
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  const auto all = readAll(reader);
  ASSERT_EQ(all.size(), 3u);
  EXPECT_EQ(all[0].start, 0);
  EXPECT_FALSE(all[0].isDated());
  EXPECT_FALSE(all[1].isDated());
  EXPECT_TRUE(all[2].isDated());
}

TEST_F(SessionLogReaderTest, NeverChangesTheLog) {
  std::string log = good() + "garbage\n" + good(1800000100, 20);
  log += good(1800000200, 30).substr(0, 40);
  fake::add(LOG, log);
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  readAll(reader);
  reader.close();
  EXPECT_EQ(fake::contents(LOG), log);
}

TEST_F(SessionLogReaderTest, ClampsTzAndDefaultsMissingFields) {
  fake::add(LOG, line("\"start\":1800000000,\"secs\":5,\"tz\":9999") +
                     line("\"start\":1800000000,\"secs\":5,\"tz\":-9999") + line("\"start\":1800000000,\"secs\":5"));
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  const auto all = readAll(reader);
  ASSERT_EQ(all.size(), 3u);
  EXPECT_EQ(all[0].utcOffsetMinutes, 840);
  EXPECT_EQ(all[1].utcOffsetMinutes, -720);
  EXPECT_EQ(all[2].utcOffsetMinutes, 0);
  EXPECT_EQ(all[2].fromBp, 0);
  EXPECT_EQ(all[2].toBp, 0);
  EXPECT_STREQ(all[2].title, "");
  EXPECT_FALSE(all[2].fromChip);
}

TEST_F(SessionLogReaderTest, TitleIsCutAtCodePointBoundary) {
  // 79 ASCII bytes, then a 2-byte character that crosses byte 80.
  const std::string title = std::string(79, 'a') + "\xC3\xA9" + "tail";
  fake::add(LOG, line("\"start\":1800000000,\"secs\":5,\"title\":\"" + title + "\""));
  SessionLogReader reader;
  ASSERT_TRUE(reader.open(0));
  SessionLogReader::Session s;
  ASSERT_TRUE(reader.next(s));
  EXPECT_EQ(std::string(s.title), std::string(79, 'a'));
}
}  // namespace
