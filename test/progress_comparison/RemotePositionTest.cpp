#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ProgressComparison.h"
#include "ProgressMapper.h"
#include "src/sync/SyncEngine.h"

namespace {

struct ToCrossPointCall {
  std::string xpath;
  float percentage;
  int currentSpineIndex;
  int totalPagesInCurrentSpine;
};

struct RichCall {
  std::string xpath;
  bool xpathAlreadyTried;
};

// Fake state behind the ProgressMapper stubs, keyed by xpath string.
struct FakeMapper {
  std::map<std::string, CrossPointPosition> mapped;
  std::map<std::string, std::optional<CrossPointPosition>> rich;
  std::vector<ToCrossPointCall> toCrossPointCalls;
  std::vector<RichCall> richCalls;

  void reset() { *this = FakeMapper{}; }
};

FakeMapper fake;

CrossPointPosition mappedPage(const int spine, const int page) {
  CrossPointPosition position{};
  position.spineIndex = spine;
  position.pageNumber = page;
  position.totalPages = 20;
  position.hasResolvedSpineIndex = true;
  position.hasMappedPage = true;
  return position;
}

CrossPointPosition withOffset(CrossPointPosition position, const uint32_t offset) {
  position.visibleTextOffset = offset;
  position.hasVisibleTextOffset = true;
  return position;
}

KOReaderProgress makeRemote(const std::string& xpath, const float percentage, const std::string& device = "remote") {
  KOReaderProgress remote{};
  remote.progress = xpath;
  remote.percentage = percentage;
  remote.device = device;
  remote.deviceId = device + "-id";
  return remote;
}

KOReaderRichPosition makeRich(const std::string& xpath) {
  KOReaderRichPosition rich;
  rich.xpath = xpath;
  return rich;
}

}  // namespace

CrossPointPosition ProgressMapper::toCrossPoint(const std::shared_ptr<Epub>&, const SavedProgressPosition& savedPos,
                                                GfxRenderer&, const int currentSpineIndex,
                                                const int totalPagesInCurrentSpine, int) {
  fake.toCrossPointCalls.push_back({savedPos.xpath, savedPos.percentage, currentSpineIndex, totalPagesInCurrentSpine});
  const auto it = fake.mapped.find(savedPos.xpath);
  return it == fake.mapped.end() ? CrossPointPosition{} : it->second;
}

std::optional<CrossPointPosition> ProgressMapper::fromRichPosition(const std::shared_ptr<Epub>&,
                                                                   const KOReaderRichPosition& richPosition,
                                                                   GfxRenderer&, const bool xpathAlreadyTried) {
  fake.richCalls.push_back({richPosition.xpath, xpathAlreadyTried});
  const auto it = fake.rich.find(richPosition.xpath);
  return it == fake.rich.end() ? std::nullopt : it->second;
}

class RemotePositionTest : public testing::Test {
 protected:
  void SetUp() override { fake.reset(); }

  syncEngine::RemoteComparison compare(const CrossPointPosition& local, const float localPercentage,
                                       KOReaderProgress& remote, std::optional<KOReaderProgress>& alternate) {
    return syncEngine::compareRemote(epub, renderer, local, localPercentage, remote, alternate);
  }

  std::shared_ptr<Epub> epub;
  GfxRenderer renderer;
  std::optional<KOReaderProgress> noAlternate;
};

TEST_F(RemotePositionTest, RemoteAhead) {
  fake.mapped["r"] = mappedPage(3, 12);
  KOReaderProgress remote = makeRemote("r", 0.5f);

  const auto result = compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  EXPECT_EQ(result.decision, ProgressComparison::RemoteAhead);
  EXPECT_EQ(result.position.spineIndex, 3);
  EXPECT_EQ(result.position.pageNumber, 12);
}

TEST_F(RemotePositionTest, LocalAhead) {
  fake.mapped["r"] = mappedPage(3, 4);
  KOReaderProgress remote = makeRemote("r", 0.3f);

  const auto result = compare(mappedPage(3, 12), 0.5f, remote, noAlternate);

  EXPECT_EQ(result.decision, ProgressComparison::LocalAhead);
  EXPECT_EQ(result.position.spineIndex, 3);
  EXPECT_EQ(result.position.pageNumber, 4);
}

TEST_F(RemotePositionTest, Synchronized) {
  fake.mapped["r"] = mappedPage(3, 7);
  KOReaderProgress remote = makeRemote("r", 0.4f);

  const auto result = compare(mappedPage(3, 7), 0.4f, remote, noAlternate);

  EXPECT_EQ(result.decision, ProgressComparison::Synchronized);
  EXPECT_EQ(result.position.spineIndex, 3);
  EXPECT_EQ(result.position.pageNumber, 7);
}

TEST_F(RemotePositionTest, UnknownWhenPositionsUnmappedAndPercentageNaN) {
  CrossPointPosition local{};
  local.spineIndex = 2;
  local.pageNumber = 1;
  KOReaderProgress remote = makeRemote("missing", std::numeric_limits<float>::quiet_NaN());

  const auto result = compare(local, std::numeric_limits<float>::quiet_NaN(), remote, noAlternate);

  EXPECT_EQ(result.decision, ProgressComparison::Unknown);
  EXPECT_FALSE(result.position.hasMappedPage);
}

TEST_F(RemotePositionTest, MappingReceivesLocalSpineAndTotalPages) {
  CrossPointPosition local = mappedPage(5, 2);
  local.totalPages = 33;
  KOReaderProgress remote = makeRemote("r", 0.5f);

  compare(local, 0.5f, remote, noAlternate);

  ASSERT_EQ(fake.toCrossPointCalls.size(), 1u);
  EXPECT_EQ(fake.toCrossPointCalls[0].xpath, "r");
  EXPECT_FLOAT_EQ(fake.toCrossPointCalls[0].percentage, 0.5f);
  EXPECT_EQ(fake.toCrossPointCalls[0].currentSpineIndex, 5);
  EXPECT_EQ(fake.toCrossPointCalls[0].totalPagesInCurrentSpine, 33);
}

TEST_F(RemotePositionTest, NoAlternateMapsOnce) {
  KOReaderProgress remote = makeRemote("r", 0.5f);

  compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  EXPECT_EQ(fake.toCrossPointCalls.size(), 1u);
}

TEST_F(RemotePositionTest, AlternateStrictlyFurtherReplacesPrimary) {
  fake.mapped["p"] = mappedPage(3, 5);
  fake.mapped["a"] = mappedPage(3, 9);
  KOReaderProgress remote = makeRemote("p", 0.3f, "primary");
  std::optional<KOReaderProgress> alternate = makeRemote("a", 0.4f, "alternate");

  const auto result = compare(mappedPage(3, 5), 0.3f, remote, alternate);

  EXPECT_EQ(remote.progress, "a");
  EXPECT_FLOAT_EQ(remote.percentage, 0.4f);
  EXPECT_EQ(remote.device, "alternate");
  EXPECT_EQ(result.position.pageNumber, 9);
  EXPECT_EQ(result.decision, ProgressComparison::RemoteAhead);
  EXPECT_EQ(fake.toCrossPointCalls.size(), 2u);
}

TEST_F(RemotePositionTest, AlternateChangesDecisionFromLocalAheadToRemoteAhead) {
  fake.mapped["p"] = mappedPage(3, 2);
  fake.mapped["a"] = mappedPage(3, 15);
  KOReaderProgress remote = makeRemote("p", 0.1f);
  std::optional<KOReaderProgress> alternate = makeRemote("a", 0.6f);
  const CrossPointPosition local = mappedPage(3, 8);

  KOReaderProgress primaryOnly = makeRemote("p", 0.1f);
  EXPECT_EQ(compare(local, 0.4f, primaryOnly, noAlternate).decision, ProgressComparison::LocalAhead);

  EXPECT_EQ(compare(local, 0.4f, remote, alternate).decision, ProgressComparison::RemoteAhead);
}

TEST_F(RemotePositionTest, AlternateEqualKeepsPrimary) {
  fake.mapped["p"] = mappedPage(3, 9);
  fake.mapped["a"] = mappedPage(3, 9);
  KOReaderProgress remote = makeRemote("p", 0.4f, "primary");
  std::optional<KOReaderProgress> alternate = makeRemote("a", 0.4f, "alternate");

  const auto result = compare(mappedPage(3, 5), 0.3f, remote, alternate);

  EXPECT_EQ(remote.progress, "p");
  EXPECT_FLOAT_EQ(remote.percentage, 0.4f);
  EXPECT_EQ(remote.device, "primary");
  EXPECT_EQ(result.position.pageNumber, 9);
  EXPECT_EQ(result.decision, ProgressComparison::RemoteAhead);
}

TEST_F(RemotePositionTest, AlternateBehindKeepsPrimary) {
  fake.mapped["p"] = mappedPage(3, 9);
  fake.mapped["a"] = mappedPage(3, 4);
  KOReaderProgress remote = makeRemote("p", 0.4f, "primary");
  std::optional<KOReaderProgress> alternate = makeRemote("a", 0.2f, "alternate");

  const auto result = compare(mappedPage(3, 5), 0.3f, remote, alternate);

  EXPECT_EQ(remote.progress, "p");
  EXPECT_EQ(remote.device, "primary");
  EXPECT_EQ(result.position.pageNumber, 9);
  EXPECT_EQ(result.decision, ProgressComparison::RemoteAhead);
}

TEST_F(RemotePositionTest, RichFallbackUsedWhenNoVisibleTextOffset) {
  fake.mapped["r"] = mappedPage(3, 4);
  fake.rich["rx"] = mappedPage(3, 11);
  KOReaderProgress remote = makeRemote("r", 0.5f);
  remote.position = makeRich("rx");

  const auto result = compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  ASSERT_EQ(fake.richCalls.size(), 1u);
  EXPECT_EQ(result.position.pageNumber, 11);
  EXPECT_EQ(result.decision, ProgressComparison::RemoteAhead);
}

TEST_F(RemotePositionTest, RichFallbackSkippedWhenOffsetExists) {
  fake.mapped["r"] = withOffset(mappedPage(3, 4), 100);
  fake.rich["rx"] = mappedPage(3, 11);
  KOReaderProgress remote = makeRemote("r", 0.5f);
  remote.position = makeRich("rx");

  const auto result = compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  EXPECT_TRUE(fake.richCalls.empty());
  EXPECT_EQ(result.position.pageNumber, 4);
}

TEST_F(RemotePositionTest, RichFallbackNulloptKeepsMappedPosition) {
  fake.mapped["r"] = mappedPage(3, 6);
  KOReaderProgress remote = makeRemote("r", 0.5f);
  remote.position = makeRich("rx");

  const auto result = compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  EXPECT_EQ(fake.richCalls.size(), 1u);
  EXPECT_EQ(result.position.pageNumber, 6);
}

TEST_F(RemotePositionTest, RichFallbackSkippedWithoutRichPosition) {
  fake.mapped["r"] = mappedPage(3, 6);
  KOReaderProgress remote = makeRemote("r", 0.5f);

  compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  EXPECT_TRUE(fake.richCalls.empty());
}

TEST_F(RemotePositionTest, XpathAlreadyTriedWhenXpathsMatch) {
  fake.mapped["same"] = mappedPage(3, 4);
  KOReaderProgress remote = makeRemote("same", 0.5f);
  remote.position = makeRich("same");

  compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  ASSERT_EQ(fake.richCalls.size(), 1u);
  EXPECT_TRUE(fake.richCalls[0].xpathAlreadyTried);
}

TEST_F(RemotePositionTest, XpathNotAlreadyTriedWhenXpathsDiffer) {
  fake.mapped["r"] = mappedPage(3, 4);
  KOReaderProgress remote = makeRemote("r", 0.5f);
  remote.position = makeRich("other");

  compare(mappedPage(3, 4), 0.3f, remote, noAlternate);

  ASSERT_EQ(fake.richCalls.size(), 1u);
  EXPECT_FALSE(fake.richCalls[0].xpathAlreadyTried);
}

TEST_F(RemotePositionTest, RichFallbackAlsoAppliesToAlternate) {
  fake.mapped["p"] = mappedPage(3, 5);
  fake.mapped["a"] = mappedPage(3, 6);
  fake.rich["ax"] = mappedPage(3, 14);
  KOReaderProgress remote = makeRemote("p", 0.3f, "primary");
  std::optional<KOReaderProgress> alternate = makeRemote("a", 0.5f, "alternate");
  alternate->position = makeRich("ax");

  const auto result = compare(mappedPage(3, 5), 0.3f, remote, alternate);

  ASSERT_EQ(fake.richCalls.size(), 1u);
  EXPECT_EQ(fake.richCalls[0].xpath, "ax");
  EXPECT_EQ(remote.device, "alternate");
  EXPECT_EQ(result.position.pageNumber, 14);
}
