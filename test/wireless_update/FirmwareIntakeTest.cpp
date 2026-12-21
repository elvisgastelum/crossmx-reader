#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "PortableSha256.h"
#include "network/ProtectedPaths.h"
#include "wirelessupdate/FirmwareIntake.h"

using namespace wirelessupdate;

namespace {

using Bytes = std::vector<uint8_t>;
using Result = std::optional<Error>;

constexpr size_t NEVER = std::numeric_limits<size_t>::max();

// Worst case sink: open() leaves a partial file even when it fails, a failed write() stores half of the data.
class FakeSink : public FirmwareSink {
 public:
  std::optional<Bytes> partial;
  std::optional<Bytes> staged;
  size_t opens = 0, writes = 0, commits = 0, discards = 0;
  size_t bytesWritten = 0;  // survives discard()
  bool failOpen = false, failCommit = false;
  size_t failWriteAfter = NEVER;  // the write() call with this index and all later ones fail

  size_t calls() const { return opens + writes + commits + discards; }

  bool open() override {
    opens++;
    partial = Bytes{};
    return !failOpen;
  }
  bool write(const uint8_t* data, size_t len) override {
    const bool fail = writes++ >= failWriteAfter;
    const size_t stored = fail ? len / 2 : len;
    if (!partial) return false;
    partial->insert(partial->end(), data, data + stored);
    bytesWritten += stored;
    return !fail;
  }
  bool commit() override {
    commits++;
    if (failCommit) return false;
    staged = std::move(partial);
    partial.reset();
    return true;
  }
  void discard() override {
    discards++;
    partial.reset();
  }
};

class FakeSha256 : public Sha256Stream {
 public:
  bool failStart = false, failUpdate = false, failFinish = false;

  bool start() override {
    sha = PortableSha256{};
    return !failStart;
  }
  bool update(const uint8_t* data, size_t len) override {
    sha.update(data, len);
    return !failUpdate;
  }
  bool finish(uint8_t (&out)[HASH_SIZE]) override {
    sha.finish(out);
    return !failFinish;
  }

 private:
  PortableSha256 sha;
};

Bytes makeImage(size_t size) {
  Bytes image(size);
  for (size_t i = 0; i < size; i++) image[i] = static_cast<uint8_t>(i * 131 + (i >> 8));
  return image;
}

Bytes withText(const char* text, size_t before, size_t after) {
  Bytes image = makeImage(before);
  image.insert(image.end(), text, text + strlen(text));
  const Bytes tail = makeImage(after);
  image.insert(image.end(), tail.begin(), tail.end());
  return image;
}

constexpr const char* FOREIGN_TAG = "CROSSPOINT-BOARD-V1:x4pro;";
constexpr const char* OWN_TAG = "CROSSPOINT-BOARD-V1:x4;";

class FirmwareIntakeTest : public testing::Test {
 protected:
  FakeSink sink;
  FakeSha256 sha;
  FirmwareIntake intake{sink, sha};
  IntakeTarget target{2 * 1024 * 1024, true, 64ull << 20};
  Bytes image = makeImage(1000);
  uint8_t computed[HASH_SIZE] = {};

  Bytes hashOf(const Bytes& data) {
    Bytes hash(HASH_SIZE);
    uint8_t out[HASH_SIZE];
    PortableSha256::hash(data.data(), data.size(), out);
    std::copy(out, out + HASH_SIZE, hash.begin());
    return hash;
  }

  // Declares the hash of `image`, whatever `size` says.
  Result begin(uint64_t size, std::string_view board = "x4", bool hashed = true) {
    declared = hashOf(image);
    if (wrongHash) declared[0] ^= 1;
    return intake.begin({size, board, hashed ? declared.data() : nullptr}, target);
  }

  // Returns the first error.
  Result send(const Bytes& data, size_t chunk) {
    for (size_t pos = 0; pos < data.size(); pos += chunk) {
      if (const Result error = intake.write(data.data() + pos, std::min(chunk, data.size() - pos))) return error;
    }
    return std::nullopt;
  }

  Result upload(size_t chunk = 97) {
    if (const Result error = begin(image.size())) return error;
    if (const Result error = send(image, chunk)) return error;
    return intake.finish(computed);
  }

  void expectNothingLeft() {
    EXPECT_FALSE(sink.partial);
    EXPECT_FALSE(sink.staged);
  }

  void expectStaged(const Bytes& expected) {
    ASSERT_TRUE(sink.staged);
    EXPECT_EQ(*sink.staged, expected);
    EXPECT_FALSE(sink.partial);
  }

  Bytes declared;
  bool wrongHash = false;
};

TEST_F(FirmwareIntakeTest, GoodUploadInUnevenChunksIsStaged) {
  begin(image.size());
  size_t pos = 0;
  for (const size_t chunk : {1, 7, 100, 3, 512, 5000}) {
    const size_t len = std::min(chunk, image.size() - pos);
    EXPECT_FALSE(intake.write(image.data() + pos, len));
    pos += len;
  }
  ASSERT_EQ(pos, image.size());
  EXPECT_FALSE(intake.finish(computed));
  expectStaged(image);
  EXPECT_EQ(Bytes(computed, computed + HASH_SIZE), hashOf(image));
  EXPECT_EQ(sink.commits, 1u);
  EXPECT_EQ(sink.discards, 0u);
}

TEST_F(FirmwareIntakeTest, RefusalsBeforeWritingTouchNothing) {
  struct Case {
    const char* name;
    uint64_t size;
    std::string_view board;
    IntakeTarget target;
    Error error;
  };
  const IntakeTarget ok = target;
  const Case cases[] = {
      {"zero size", 0, "x4", ok, Error::BadRequest},
      {"other board", 1000, "x4pro", ok, Error::WrongBoard},
      {"prefix of board", 1000, "x", ok, Error::WrongBoard},
      {"empty board", 1000, "", ok, Error::WrongBoard},
      {"too large", 1001, "x4", {1000, true, ok.sdFree}, Error::TooLarge},
      {"no SD", 1000, "x4", {ok.slotSize, false, ok.sdFree}, Error::NoSd},
      {"low space", 1000, "x4", {ok.slotSize, true, 1000 + FREE_SPACE_MARGIN - 1}, Error::NotEnoughSpace},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    target = c.target;
    EXPECT_EQ(intake.begin({c.size, c.board, nullptr}, target), Result(c.error));
    EXPECT_EQ(sink.calls(), 0u);
  }
}

TEST_F(FirmwareIntakeTest, SizeBoundaries) {
  target.slotSize = 1000;
  EXPECT_FALSE(begin(1000));
  intake.abort();
  EXPECT_EQ(begin(1001), Result(Error::TooLarge));

  target.slotSize = 6553600;
  EXPECT_FALSE(begin(MAX_FIRMWARE_SIZE));
  intake.abort();
  EXPECT_EQ(begin(MAX_FIRMWARE_SIZE + 1), Result(Error::TooLarge));
  EXPECT_EQ(begin((1ull << 32) + 1), Result(Error::TooLarge));
  EXPECT_EQ(maxImageSize(1000), 1000u);
  EXPECT_EQ(maxImageSize(6553600), MAX_FIRMWARE_SIZE);
}

TEST_F(FirmwareIntakeTest, SizeCapMatchesTheBuildGuard) { EXPECT_EQ(MAX_FIRMWARE_SIZE, BUILD_FIRMWARE_SIZE_CAP); }

TEST_F(FirmwareIntakeTest, FreeSpaceMarginIsExact) {
  target.sdFree = 1000 + FREE_SPACE_MARGIN - 1;
  EXPECT_EQ(begin(1000), Result(Error::NotEnoughSpace));
  target.sdFree = 1000 + FREE_SPACE_MARGIN;
  EXPECT_FALSE(begin(1000));
}

TEST_F(FirmwareIntakeTest, RefusalsComeInTheDocumentedOrder) {
  target = {1000, false, 0};
  EXPECT_EQ(begin(5000, "x4pro"), Result(Error::WrongBoard));
  EXPECT_EQ(begin(5000), Result(Error::TooLarge));
  EXPECT_EQ(begin(1000), Result(Error::NoSd));
  target.sdPresent = true;
  EXPECT_EQ(begin(1000), Result(Error::NotEnoughSpace));
  EXPECT_EQ(sink.calls(), 0u);
}

TEST_F(FirmwareIntakeTest, UploadLongerThanDeclaredIsAborted) {
  begin(100);
  EXPECT_FALSE(intake.write(image.data(), 99));
  EXPECT_EQ(intake.write(image.data(), 2), Result(Error::UploadAborted));
  EXPECT_EQ(sink.bytesWritten, 99u);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, SingleChunkLongerThanDeclaredWritesNothing) {
  begin(100);
  EXPECT_EQ(intake.write(image.data(), 101), Result(Error::UploadAborted));
  EXPECT_EQ(sink.bytesWritten, 0u);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, ShortUploadIsAborted) {
  begin(100);
  EXPECT_FALSE(intake.write(image.data(), 50));
  EXPECT_EQ(intake.finish(computed), Result(Error::UploadAborted));
  EXPECT_EQ(sink.commits, 0u);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, EmptyUploadIsAborted) {
  begin(100);
  EXPECT_EQ(intake.finish(computed), Result(Error::UploadAborted));
  EXPECT_EQ(sink.commits, 0u);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, WrongHashIsRefusedWithoutCommit) {
  wrongHash = true;
  ASSERT_FALSE(begin(image.size()));
  EXPECT_FALSE(send(image, 100));
  EXPECT_EQ(intake.finish(computed), Result(Error::BadHash));
  EXPECT_EQ(sink.commits, 0u);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, MissingHashIsAcceptedAndComputedIsFilled) {
  ASSERT_FALSE(begin(image.size(), "x4", false));
  EXPECT_FALSE(send(image, 100));
  EXPECT_FALSE(intake.finish(computed));
  expectStaged(image);
  EXPECT_EQ(Bytes(computed, computed + HASH_SIZE), hashOf(image));
}

TEST_F(FirmwareIntakeTest, ForeignTagIsRefusedAtEverySplitPoint) {
  image = withText(FOREIGN_TAG, 50, 50);
  const size_t tagEnd = 50 + strlen(FOREIGN_TAG);
  for (size_t split = 1; split < image.size(); split++) {
    SCOPED_TRACE(split);
    sink = FakeSink{};
    ASSERT_FALSE(begin(image.size()));
    const Bytes first(image.begin(), image.begin() + split);
    const Bytes second(image.begin() + split, image.end());
    Result error = send(first, first.size());
    if (!error) error = send(second, second.size());
    EXPECT_EQ(error, Result(Error::WrongBoard));
    EXPECT_LT(sink.bytesWritten, tagEnd);
    EXPECT_LE(sink.bytesWritten, split);
    expectNothingLeft();
  }
}

TEST_F(FirmwareIntakeTest, ForeignTagIsRefusedByteByByte) {
  image = withText(FOREIGN_TAG, 50, 50);
  const size_t tagEnd = 50 + strlen(FOREIGN_TAG);
  ASSERT_FALSE(begin(image.size()));
  EXPECT_EQ(send(image, 1), Result(Error::WrongBoard));
  EXPECT_EQ(sink.bytesWritten, tagEnd - 1);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, OwnTagAndUntaggedImagesAreAccepted) {
  image = withText(OWN_TAG, 50, 50);
  EXPECT_FALSE(upload(1));
  expectStaged(image);

  image = makeImage(300);
  EXPECT_FALSE(upload());
  expectStaged(image);
}

TEST_F(FirmwareIntakeTest, SinkAndHashFailuresAbortTheUpload) {
  const std::pair<const char*, std::function<void()>> cases[] = {
      {"open", [&] { sink.failOpen = true; }},         {"write", [&] { sink.failWriteAfter = 2; }},
      {"commit", [&] { sink.failCommit = true; }},     {"hash start", [&] { sha.failStart = true; }},
      {"hash update", [&] { sha.failUpdate = true; }}, {"hash finish", [&] { sha.failFinish = true; }},
  };
  for (const auto& [name, inject] : cases) {
    SCOPED_TRACE(name);
    sink = FakeSink{};
    sha = FakeSha256{};
    inject();
    EXPECT_EQ(upload(100), Result(Error::UploadAborted));
    EXPECT_EQ(sink.opens, sink.discards);
    expectNothingLeft();
  }
}

TEST_F(FirmwareIntakeTest, AbortDiscardsARunningUpload) {
  begin(image.size());
  intake.write(image.data(), 100);
  intake.abort();
  EXPECT_EQ(sink.discards, 1u);
  expectNothingLeft();
  intake.abort();
  EXPECT_EQ(sink.discards, 1u);
}

TEST_F(FirmwareIntakeTest, DestructorDiscardsARunningUpload) {
  {
    FirmwareIntake local(sink, sha);
    ASSERT_FALSE(local.begin({image.size(), "x4", nullptr}, target));
    local.write(image.data(), 100);
  }
  EXPECT_EQ(sink.discards, 1u);
  expectNothingLeft();
}

TEST_F(FirmwareIntakeTest, AbortAfterSuccessKeepsTheStagedFile) {
  ASSERT_FALSE(upload());
  intake.abort();
  EXPECT_EQ(sink.discards, 0u);
  expectStaged(image);
}

TEST_F(FirmwareIntakeTest, AbortWithoutUploadDoesNothing) {
  intake.abort();
  EXPECT_EQ(sink.calls(), 0u);
}

TEST_F(FirmwareIntakeTest, ErrorsRepeatAfterAFailureWithoutSinkCalls) {
  ASSERT_EQ(begin(target.slotSize + 1), Result(Error::TooLarge));
  EXPECT_EQ(intake.write(image.data(), 10), Result(Error::TooLarge));
  EXPECT_EQ(intake.finish(computed), Result(Error::TooLarge));
  EXPECT_EQ(sink.calls(), 0u);

  image = withText(FOREIGN_TAG, 10, 10);
  ASSERT_FALSE(begin(image.size()));
  ASSERT_EQ(send(image, image.size()), Result(Error::WrongBoard));
  const size_t calls = sink.calls();
  EXPECT_EQ(intake.write(image.data(), 10), Result(Error::WrongBoard));
  EXPECT_EQ(intake.finish(computed), Result(Error::WrongBoard));
  EXPECT_EQ(sink.calls(), calls);
}

TEST_F(FirmwareIntakeTest, CallsOutsideAnUploadAreAbortedAndLeaveTheStagedFileAlone) {
  EXPECT_EQ(intake.write(image.data(), 10), Result(Error::UploadAborted));
  EXPECT_EQ(intake.finish(computed), Result(Error::UploadAborted));
  EXPECT_EQ(sink.calls(), 0u);

  ASSERT_FALSE(upload());
  const size_t calls = sink.calls();
  EXPECT_EQ(intake.write(image.data(), 10), Result(Error::UploadAborted));
  EXPECT_EQ(intake.finish(computed), Result(Error::UploadAborted));
  EXPECT_EQ(sink.calls(), calls);
  expectStaged(image);
}

TEST_F(FirmwareIntakeTest, UploadCanRestartAfterAFailure) {
  ASSERT_EQ(begin(target.slotSize + 1), Result(Error::TooLarge));
  EXPECT_FALSE(upload());
  expectStaged(image);
}

TEST_F(FirmwareIntakeTest, RestartResetsTagScannerAfterAPartialTag) {
  // The first upload stops after "...x4", so a leaked scanner would read "pro;" below as a foreign board.
  ASSERT_FALSE(begin(1000));
  const std::string partialTag(OWN_TAG, strlen(OWN_TAG) - 1);
  intake.write(reinterpret_cast<const uint8_t*>(partialTag.data()), partialTag.size());
  intake.abort();

  const std::string rest = "pro;";
  image = makeImage(500);
  image.insert(image.begin(), rest.begin(), rest.end());
  EXPECT_FALSE(upload());
  expectStaged(image);
}

TEST_F(FirmwareIntakeTest, RestartAfterForeignTagResetsEverything) {
  image = withText(FOREIGN_TAG, 20, 20);
  ASSERT_FALSE(begin(image.size()));
  ASSERT_EQ(send(image, 1), Result(Error::WrongBoard));
  const size_t written = sink.bytesWritten;

  image = makeImage(700);
  EXPECT_FALSE(upload(64));
  expectStaged(image);
  EXPECT_EQ(sink.bytesWritten, written + image.size());
  EXPECT_EQ(Bytes(computed, computed + HASH_SIZE), hashOf(image));
}

TEST_F(FirmwareIntakeTest, SecondBeginIsBusyAndLeavesTheFirstUploadAlone) {
  ASSERT_FALSE(begin(image.size()));
  ASSERT_FALSE(send(Bytes(image.begin(), image.begin() + 400), 100));
  EXPECT_EQ(begin(image.size()), Result(Error::Busy));
  EXPECT_EQ(sink.opens, 1u);
  EXPECT_EQ(sink.discards, 0u);
  EXPECT_FALSE(send(Bytes(image.begin() + 400, image.end()), 100));
  EXPECT_FALSE(intake.finish(computed));
  expectStaged(image);
}

TEST_F(FirmwareIntakeTest, FailedUploadLeavesAnOlderStagedFileUntouched) {
  const Bytes older = makeImage(77);
  sink.staged = older;
  wrongHash = true;
  ASSERT_FALSE(begin(image.size()));
  send(image, 100);
  EXPECT_EQ(intake.finish(computed), Result(Error::BadHash));
  EXPECT_EQ(sink.staged, older);
  EXPECT_FALSE(sink.partial);
}

TEST_F(FirmwareIntakeTest, FixedPathsLiveInTheProtectedStageDirectory) {
  const std::string dir = std::string(protectedpaths::FW_STAGE_DIR) + "/";
  EXPECT_EQ(std::string(STAGED_FIRMWARE_PATH).rfind(dir, 0), 0u);
  EXPECT_EQ(std::string(PARTIAL_FIRMWARE_PATH).rfind(dir, 0), 0u);
  EXPECT_TRUE(protectedpaths::isSensitivePath(STAGED_FIRMWARE_PATH));
  EXPECT_TRUE(protectedpaths::isSensitivePath(PARTIAL_FIRMWARE_PATH));
}

TEST_F(FirmwareIntakeTest, ZeroLengthWriteIsAcceptedMidUpload) {
  ASSERT_FALSE(begin(image.size()));
  EXPECT_FALSE(intake.write(image.data(), 500));
  EXPECT_FALSE(intake.write(image.data() + 500, 0));
  EXPECT_FALSE(intake.write(image.data() + 500, 500));
  EXPECT_FALSE(intake.finish(computed));
  expectStaged(image);
}

}  // namespace
