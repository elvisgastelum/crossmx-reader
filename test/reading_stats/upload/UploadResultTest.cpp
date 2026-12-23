#include <HalStorage.h>
#include <gtest/gtest.h>

#include <string>

#include "UploadState.h"

// The last-upload record: its own 12-byte file, apart from reading_stats_upload.bin.

namespace {

using Result = UploadState::Result;

class UploadResultTest : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }

  static constexpr char ACCOUNT[] = "user@sync.test";

  // The stored file with one byte changed.
  static void patchByte(const size_t at, const char value) {
    std::string file = fake::contents(UploadState::RESULT_PATH);
    file[at] = value;
    fake::add(UploadState::RESULT_PATH, file);
  }
};

TEST_F(UploadResultTest, NothingStoredReadsAsNone) {
  const UploadState::LastUpload last = UploadState::lastUpload(ACCOUNT);
  EXPECT_EQ(Result::NONE, last.result);
  EXPECT_EQ(0u, last.at);
}

TEST_F(UploadResultTest, UploadedRoundTripsWithItsTime) {
  ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 0x01020304u, ACCOUNT));
  const UploadState::LastUpload last = UploadState::lastUpload(ACCOUNT);
  EXPECT_EQ(Result::UPLOADED, last.result);
  EXPECT_EQ(0x01020304u, last.at);
  // Version 1, result 1, two zero bytes, the time, then the account hash, little-endian.
  const std::string file = fake::contents(UploadState::RESULT_PATH);
  ASSERT_EQ(12u, file.size());
  EXPECT_EQ(std::string("\x01\x01\x00\x00\x04\x03\x02\x01", 8), file.substr(0, 8));
  EXPECT_NE(std::string(4, '\0'), file.substr(8));
}

TEST_F(UploadResultTest, FailedRoundTripsAndReplacesThePreviousRecord) {
  ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 1000, ACCOUNT));
  ASSERT_TRUE(UploadState::recordResult(Result::FAILED, 0, ACCOUNT));
  const UploadState::LastUpload last = UploadState::lastUpload(ACCOUNT);
  EXPECT_EQ(Result::FAILED, last.result);
  EXPECT_EQ(0u, last.at);
  EXPECT_EQ(12u, fake::contents(UploadState::RESULT_PATH).size());
}

TEST_F(UploadResultTest, WrongVersionReadsAsNone) {
  ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 5, ACCOUNT));
  patchByte(0, '\x02');
  EXPECT_EQ(Result::NONE, UploadState::lastUpload(ACCOUNT).result);
}

TEST_F(UploadResultTest, UnknownResultByteReadsAsNone) {
  for (const char bad : {'\x00', '\x03', '\xff'}) {
    ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 5, ACCOUNT));
    patchByte(1, bad);
    const UploadState::LastUpload last = UploadState::lastUpload(ACCOUNT);
    EXPECT_EQ(Result::NONE, last.result) << static_cast<int>(bad);
    EXPECT_EQ(0u, last.at) << static_cast<int>(bad);
  }
}

TEST_F(UploadResultTest, ShortFileReadsAsNone) {
  ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 5, ACCOUNT));
  fake::add(UploadState::RESULT_PATH, fake::contents(UploadState::RESULT_PATH).substr(0, 11));
  EXPECT_EQ(Result::NONE, UploadState::lastUpload(ACCOUNT).result);
  fake::add(UploadState::RESULT_PATH, "");
  EXPECT_EQ(Result::NONE, UploadState::lastUpload(ACCOUNT).result);
}

TEST_F(UploadResultTest, AnotherAccountReadsAsNone) {
  ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 1000, ACCOUNT));
  const UploadState::LastUpload other = UploadState::lastUpload("other@sync.test");
  EXPECT_EQ(Result::NONE, other.result);
  EXPECT_EQ(0u, other.at);
  EXPECT_EQ(Result::UPLOADED, UploadState::lastUpload(ACCOUNT).result);
  // The empty account (not signed in) is its own account too.
  EXPECT_EQ(Result::NONE, UploadState::lastUpload("").result);
}

TEST_F(UploadResultTest, FailedWriteReturnsFalse) {
  fake::failWrite = 0;
  EXPECT_FALSE(UploadState::recordResult(Result::UPLOADED, 5, ACCOUNT));
  EXPECT_EQ(Result::NONE, UploadState::lastUpload(ACCOUNT).result);
}

TEST_F(UploadResultTest, RecordingLeavesTheUploadStateFileUntouched) {
  const std::string state(32, 'x');
  fake::add(UploadState::PATH, state);
  ASSERT_TRUE(UploadState::recordResult(Result::UPLOADED, 77, ACCOUNT));
  EXPECT_EQ(state, fake::contents(UploadState::PATH));
  EXPECT_NE(std::string(UploadState::PATH), std::string(UploadState::RESULT_PATH));
}

}  // namespace
