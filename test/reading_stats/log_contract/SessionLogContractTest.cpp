#include <ArduinoJson.h>
#include <FakeState.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "sync/ReadingSessionLog.h"

namespace {
constexpr char LOG_PATH[] = "/.crosspoint/reading_sessions.jsonl";
const std::string DOC_ID = "0123456789abcdef0123456789abcdef";

class SessionLogContract : public ::testing::Test {
 protected:
  void SetUp() override { fake::resetAll(); }

  static bool appendSession(const bool fromChip = false, const std::string& id = DOC_ID) {
    return readingSessionLog::append(id, "/books/book.epub", "Book", 1800000000, fromChip, 600, 1200, 1500);
  }
};

TEST_F(SessionLogContract, AppendWritesOneParsableLine) {
  ASSERT_TRUE(appendSession());
  const std::string log = fake::contents(LOG_PATH);
  ASSERT_FALSE(log.empty());
  EXPECT_EQ(log.back(), '\n');
  EXPECT_EQ(log.find('\n'), log.size() - 1);

  JsonDocument doc;
  ASSERT_FALSE(deserializeJson(doc, log));
  EXPECT_EQ(doc["doc"].as<std::string>(), DOC_ID);
  EXPECT_EQ(doc["secs"].as<int>(), 600);
  EXPECT_EQ(doc["from"].as<int>(), 1200);
  EXPECT_EQ(doc["to"].as<int>(), 1500);
  EXPECT_EQ(doc["title"].as<std::string>(), "Book");
  EXPECT_EQ(doc["path"].as<std::string>(), "/books/book.epub");
}

std::vector<std::string> keysOf(const std::string& line, JsonDocument& doc) {
  EXPECT_FALSE(deserializeJson(doc, line));
  std::vector<std::string> keys;
  for (JsonPair pair : doc.as<JsonObject>()) keys.push_back(pair.key().c_str());
  return keys;
}

// The order is the code's (ReadingSessionLog.cpp), which puts title before path, unlike the header comment.
TEST_F(SessionLogContract, KeyOrderWithoutChipClock) {
  ASSERT_TRUE(appendSession(false));
  JsonDocument doc;
  const std::vector<std::string> expected = {"doc", "start", "secs", "tz", "from", "to", "title", "path"};
  EXPECT_EQ(keysOf(fake::contents(LOG_PATH), doc), expected);
  EXPECT_TRUE(doc["start"].is<int64_t>());
  EXPECT_TRUE(doc["tz"].is<int>());  // depends on the host TZ
}

TEST_F(SessionLogContract, KeyOrderWithChipClock) {
  ASSERT_TRUE(appendSession(true));
  JsonDocument doc;
  const std::vector<std::string> expected = {"doc", "start", "secs", "tz", "from", "to", "title", "path", "clk"};
  EXPECT_EQ(keysOf(fake::contents(LOG_PATH), doc), expected);
  EXPECT_EQ(doc["clk"].as<int>(), 1);
  EXPECT_TRUE(doc["start"].is<int64_t>());
  EXPECT_TRUE(doc["tz"].is<int>());
}

TEST_F(SessionLogContract, BadDocumentIdIsRejected) {
  EXPECT_FALSE(appendSession(false, std::string(31, 'a')));
  EXPECT_FALSE(appendSession(false, std::string(31, 'a') + "g"));
  EXPECT_FALSE(Storage.exists(LOG_PATH));
}
}  // namespace
