#include <ForkOta.h>
#include <gtest/gtest.h>

#include <cstring>

using crossmx_ota::isNewerThan;

TEST(ForkOta, NewerUpstreamBaseIsOffered) {
  EXPECT_TRUE(isNewerThan("crossmx-v2.1.1", "crossmx-v2.1.0"));
  EXPECT_TRUE(isNewerThan("crossmx-v2.2.0", "crossmx-v2.1.9"));
  EXPECT_TRUE(isNewerThan("crossmx-v3.0.0", "crossmx-v2.9.9"));
  EXPECT_TRUE(isNewerThan("crossmx-v2.10.0", "crossmx-v2.9.0"));
}

TEST(ForkOta, NewerForkRevisionIsOffered) {
  EXPECT_TRUE(isNewerThan("crossmx-v2.1.0.1", "crossmx-v2.1.0"));
  EXPECT_TRUE(isNewerThan("crossmx-v2.1.0.2", "crossmx-v2.1.0.1"));
  EXPECT_TRUE(isNewerThan("crossmx-v2.1.0.10", "crossmx-v2.1.0.9"));
}

TEST(ForkOta, UpstreamBaseWinsOverForkRevision) {
  EXPECT_TRUE(isNewerThan("crossmx-v2.2.0", "crossmx-v2.1.0.9"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.1.0.9", "crossmx-v2.2.0"));
}

TEST(ForkOta, EqualOrOlderIsNotOffered) {
  EXPECT_FALSE(isNewerThan("crossmx-v2.1.0", "crossmx-v2.1.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.1.0", "crossmx-v2.1.0.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.1.0.0", "crossmx-v2.1.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.1.0", "crossmx-v2.1.0.1"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.0.9", "crossmx-v2.1.0"));
}

TEST(ForkOta, UpstreamVersionsAreRejected) {
  EXPECT_FALSE(isNewerThan("2.2.0", "crossmx-v2.1.0"));
  EXPECT_FALSE(isNewerThan("v2.2.0", "crossmx-v2.1.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0", "2.1.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0", "2.1.0-dev-some-branch-abc1234"));
}

TEST(ForkOta, DevAndCandidateBuildsAreRejected) {
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0", "crossmx-dev-02aea"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0", "crossmx-dev-12345"));
  EXPECT_FALSE(isNewerThan("crossmx-dev-02aea", "crossmx-v2.1.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0", "crossmx-v2.1.0-dev-some-branch-abc1234"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0", "crossmx-v2.1.0-rc+abc1234"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.2.0-rc+abc1234", "crossmx-v2.1.0"));
}

TEST(ForkOta, MalformedVersionsAreRejected) {
  const char* const malformed[] = {
      "",
      "crossmx-v",
      "crossmx-v9",
      "crossmx-v9.9",
      "crossmx-v9.9.",
      "crossmx-v9..9",
      "crossmx-v9.9.9.",
      "crossmx-v9.9.9.9.9",
      "crossmx-v9.9.9 ",
      "crossmx-v 9.9.9",
      "crossmx-v-9.9.9",
      "crossmx-v+9.9.9",
      "crossmx-v9.9.x",
      "crossmx-v9.9.9x",
      "crossmx-v4294967297.9.9",
      "xcrossmx-v9.9.9",
      "CROSSMX-V9.9.9",
  };
  for (const char* version : malformed) {
    SCOPED_TRACE(version);
    EXPECT_FALSE(isNewerThan(version, "crossmx-v2.1.0"));
    EXPECT_FALSE(isNewerThan("crossmx-v99.0.0", version));
  }
  EXPECT_FALSE(isNewerThan(nullptr, "crossmx-v2.1.0"));
  EXPECT_FALSE(isNewerThan("crossmx-v2.1.0", nullptr));
}

TEST(ForkOta, AssetNameIsTagPlusBoardSuffix) {
  char name[48];
  crossmx_ota::formatAssetName(name, sizeof(name), "crossmx-v2.1.0", "-x3-x4");
  EXPECT_STREQ(name, "crossmx-v2.1.0-x3-x4.bin");
  crossmx_ota::formatAssetName(name, sizeof(name), "crossmx-v2.1.0.1", "-x4pro");
  EXPECT_STREQ(name, "crossmx-v2.1.0.1-x4pro.bin");
}

TEST(ForkOta, ReleaseUrlPointsAtTheFork) {
  EXPECT_STREQ(crossmx_ota::latestReleaseUrl,
               "https://api.github.com/repos/elvisgastelum/crossmx-reader/releases/latest");
}
