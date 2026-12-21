#include <ArduinoJson.h>
#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <string>

#include "PortableSha256.h"
#include "wirelessupdate/Crypto.h"
#include "wirelessupdate/Protocol.h"

using namespace wirelessupdate;

namespace {

template <size_t N>
void fromHex(const char* hex, uint8_t (&out)[N]) {
  ASSERT_NE(hex, nullptr);
  ASSERT_EQ(strlen(hex), 2 * N);
  for (size_t i = 0; i < N; i++) out[i] = static_cast<uint8_t>(std::stoi(std::string(hex + 2 * i, 2), nullptr, 16));
}

std::string toHex(const uint8_t (&bytes)[HASH_SIZE]) {
  std::string hex;
  char pair[3];
  for (const uint8_t byte : bytes) {
    snprintf(pair, sizeof(pair), "%02x", byte);
    hex += pair;
  }
  return hex;
}

bool failingHash(const uint8_t*, size_t, uint8_t (&)[HASH_SIZE]) { return false; }

class WirelessUpdateCrypto : public testing::Test {
 protected:
  void SetUp() override {
    std::ifstream file(WIRELESS_UPDATE_VECTORS);
    ASSERT_TRUE(file.is_open());
    ASSERT_FALSE(deserializeJson(vectors, file));
    ASSERT_GT(vectors["derive"].size(), 1u);
    ASSERT_GT(vectors["proof"].size(), 0u);

    const JsonObject first = vectors["proof"][0];
    fromHex(first["key"], key);
    fromHex(first["nonce"], claim.nonce);
    fromHex(first["fileSha256"], claim.fileSha256);
    claim.size = first["size"];
    claim.board = first["board"].as<const char*>();
    fromHex(first["proof"], proof);
  }

  bool verify() const { return verifyProof(PortableSha256::hash, key, claim, proof); }

  JsonDocument vectors;
  uint8_t key[HASH_SIZE];
  UploadClaim claim;
  uint8_t proof[HASH_SIZE];
};

}  // namespace

TEST_F(WirelessUpdateCrypto, VectorsMatchTheProtocolVersion) {
  EXPECT_EQ(vectors["protocol"].as<int>(), PROTOCOL_VERSION);
}

TEST_F(WirelessUpdateCrypto, DerivesTheKnownKeys) {
  for (const JsonObject vector : vectors["derive"].as<JsonArray>()) {
    uint8_t secret[HASH_SIZE];
    uint8_t derived[HASH_SIZE];
    fromHex(vector["secret"], secret);
    ASSERT_TRUE(deriveComputerKey(PortableSha256::hash, secret, vector["computerId"].as<const char*>(), derived));
    EXPECT_EQ(toHex(derived), vector["key"].as<std::string>());
  }
}

TEST_F(WirelessUpdateCrypto, TwoComputerIdsGiveTwoKeys) {
  uint8_t secret[HASH_SIZE] = {};
  uint8_t first[HASH_SIZE];
  uint8_t second[HASH_SIZE];
  ASSERT_TRUE(deriveComputerKey(PortableSha256::hash, secret, "0123456789abcdef", first));
  ASSERT_TRUE(deriveComputerKey(PortableSha256::hash, secret, "0123456789abcdee", second));
  EXPECT_NE(toHex(first), toHex(second));
}

TEST_F(WirelessUpdateCrypto, ComputesTheKnownProofs) {
  for (const JsonObject vector : vectors["proof"].as<JsonArray>()) {
    uint8_t computed[HASH_SIZE];
    fromHex(vector["key"], key);
    fromHex(vector["nonce"], claim.nonce);
    fromHex(vector["fileSha256"], claim.fileSha256);
    claim.size = vector["size"];
    claim.board = vector["board"].as<const char*>();
    ASSERT_TRUE(computeProof(PortableSha256::hash, key, claim, computed));
    EXPECT_EQ(toHex(computed), vector["proof"].as<std::string>());
    fromHex(vector["proof"], proof);
    EXPECT_TRUE(verify());
  }
}

TEST_F(WirelessUpdateCrypto, AnyChangedBitFailsTheProof) {
  ASSERT_TRUE(verify());
  const auto expectEveryBitCounts = [this](uint8_t* bytes, const size_t len) {
    for (size_t bit = 0; bit < len * 8; bit++) {
      bytes[bit / 8] ^= 1u << (bit % 8);
      EXPECT_FALSE(verify()) << "bit " << bit;
      bytes[bit / 8] ^= 1u << (bit % 8);
    }
  };
  expectEveryBitCounts(claim.nonce, sizeof(claim.nonce));
  expectEveryBitCounts(claim.fileSha256, sizeof(claim.fileSha256));
  expectEveryBitCounts(key, sizeof(key));
  expectEveryBitCounts(proof, sizeof(proof));
  for (int bit = 0; bit < 64; bit++) {
    claim.size ^= uint64_t{1} << bit;
    EXPECT_FALSE(verify()) << "size bit " << bit;
    claim.size ^= uint64_t{1} << bit;
  }
  std::string board(claim.board);
  claim.board = board;
  expectEveryBitCounts(reinterpret_cast<uint8_t*>(board.data()), board.size());
  EXPECT_TRUE(verify());
}

TEST_F(WirelessUpdateCrypto, RefusesIdsAndBoardsOutsideTheLimits) {
  uint8_t out[HASH_SIZE];
  const std::string longestId(MAX_COMPUTER_ID_LENGTH, 'a');
  EXPECT_TRUE(deriveComputerKey(PortableSha256::hash, key, longestId, out));
  EXPECT_FALSE(deriveComputerKey(PortableSha256::hash, key, longestId + "a", out));
  const std::string shortestId(MIN_COMPUTER_ID_LENGTH, 'a');
  EXPECT_TRUE(deriveComputerKey(PortableSha256::hash, key, shortestId, out));
  EXPECT_FALSE(deriveComputerKey(PortableSha256::hash, key, shortestId.substr(1), out));

  const std::string longestBoard(MAX_BOARD_LENGTH, 'b');
  claim.board = longestBoard;
  EXPECT_TRUE(computeProof(PortableSha256::hash, key, claim, out));
  const std::string tooLong = longestBoard + "b";
  claim.board = tooLong;
  EXPECT_FALSE(computeProof(PortableSha256::hash, key, claim, out));
  EXPECT_FALSE(verify());
  claim.board = "";
  EXPECT_FALSE(computeProof(PortableSha256::hash, key, claim, out));
}

TEST_F(WirelessUpdateCrypto, HashFailureNeverVerifies) {
  uint8_t out[HASH_SIZE];
  EXPECT_FALSE(deriveComputerKey(failingHash, key, "0123456789abcdef", out));
  EXPECT_FALSE(computeProof(failingHash, key, claim, out));
  EXPECT_FALSE(verifyProof(failingHash, key, claim, proof));
}

TEST(WirelessUpdateProtocol, ErrorCodesAndStatusesAreTheDocumentedOnes) {
  const struct {
    Error error;
    const char* code;
    int status;
  } expected[] = {
      {Error::Busy, "busy", 409},
      {Error::Denied, "denied", 403},
      {Error::TimedOut, "timed_out", 410},
      {Error::RateLimited, "rate_limited", 429},
      {Error::NotReady, "not_ready", 503},
      {Error::NoSd, "no_sd", 503},
      {Error::NotEnoughSpace, "not_enough_space", 507},
      {Error::TooLarge, "too_large", 413},
      {Error::WrongBoard, "wrong_board", 422},
      {Error::BadProof, "bad_proof", 403},
      {Error::BadToken, "bad_token", 403},
      {Error::BadHash, "bad_hash", 422},
      {Error::UploadAborted, "upload_aborted", 400},
      {Error::BadRequest, "bad_request", 400},
  };
  for (const auto& e : expected) {
    EXPECT_STREQ(errorCode(e.error), e.code);
    EXPECT_EQ(httpStatus(e.error), e.status) << e.code;
  }
}
