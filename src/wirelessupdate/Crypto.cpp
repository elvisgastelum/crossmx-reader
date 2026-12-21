#include "Crypto.h"

#include <algorithm>
#include <cstring>

#ifdef ESP_PLATFORM
#include <wolfssl/wolfcrypt/hash.h>
#endif

namespace wirelessupdate {

namespace {

constexpr size_t BLOCK_SIZE = 64;  // SHA-256 input block, which HMAC pads its key to
constexpr size_t SIZE_FIELD = sizeof(uint64_t);
constexpr size_t MAX_PROOF_MESSAGE = NONCE_SIZE + HASH_SIZE + SIZE_FIELD + 1 + MAX_BOARD_LENGTH;
constexpr size_t MAX_MESSAGE = std::max(MAX_PROOF_MESSAGE, MAX_COMPUTER_ID_LENGTH);

static_assert(MAX_BOARD_LENGTH <= UINT8_MAX, "the board length travels in one byte");

// RFC 2104 HMAC for messages of at most MAX_MESSAGE bytes.
bool hmacSha256(const Sha256Fn sha256, const uint8_t (&key)[HASH_SIZE], const uint8_t* message, const size_t len,
                uint8_t (&out)[HASH_SIZE]) {
  if (len > MAX_MESSAGE) return false;

  uint8_t inner[BLOCK_SIZE + MAX_MESSAGE];
  uint8_t outer[BLOCK_SIZE + HASH_SIZE];
  memset(inner, 0x36, BLOCK_SIZE);
  memset(outer, 0x5c, BLOCK_SIZE);
  for (size_t i = 0; i < HASH_SIZE; i++) {
    inner[i] ^= key[i];
    outer[i] ^= key[i];
  }
  memcpy(inner + BLOCK_SIZE, message, len);

  uint8_t innerHash[HASH_SIZE];
  if (!sha256(inner, BLOCK_SIZE + len, innerHash)) return false;
  memcpy(outer + BLOCK_SIZE, innerHash, HASH_SIZE);
  return sha256(outer, sizeof(outer), out);
}

}  // namespace

#ifdef ESP_PLATFORM
bool wolfsslSha256(const uint8_t* data, const size_t len, uint8_t (&out)[HASH_SIZE]) {
  return wc_Sha256Hash(data, static_cast<word32>(len), out) == 0;
}
#endif

bool deriveComputerKey(const Sha256Fn sha256, const uint8_t (&secret)[HASH_SIZE], const std::string_view computerId,
                       uint8_t (&key)[HASH_SIZE]) {
  if (computerId.size() < MIN_COMPUTER_ID_LENGTH || computerId.size() > MAX_COMPUTER_ID_LENGTH) return false;
  return hmacSha256(sha256, secret, reinterpret_cast<const uint8_t*>(computerId.data()), computerId.size(), key);
}

bool computeProof(const Sha256Fn sha256, const uint8_t (&key)[HASH_SIZE], const UploadClaim& claim,
                  uint8_t (&proof)[HASH_SIZE]) {
  if (claim.board.empty() || claim.board.size() > MAX_BOARD_LENGTH) return false;

  uint8_t message[MAX_PROOF_MESSAGE];
  uint8_t* out = std::copy_n(claim.nonce, NONCE_SIZE, message);
  out = std::copy_n(claim.fileSha256, HASH_SIZE, out);
  for (size_t i = 0; i < SIZE_FIELD; i++) *out++ = static_cast<uint8_t>(claim.size >> (8 * (SIZE_FIELD - 1 - i)));
  *out++ = static_cast<uint8_t>(claim.board.size());
  out = std::copy_n(claim.board.data(), claim.board.size(), out);
  return hmacSha256(sha256, key, message, static_cast<size_t>(out - message), proof);
}

bool verifyProof(const Sha256Fn sha256, const uint8_t (&key)[HASH_SIZE], const UploadClaim& claim,
                 const uint8_t (&proof)[HASH_SIZE]) {
  uint8_t expected[HASH_SIZE];
  return computeProof(sha256, key, claim, expected) && constantTimeEqual(expected, proof, HASH_SIZE);
}

bool constantTimeEqual(const uint8_t* a, const uint8_t* b, const size_t len) {
  volatile uint8_t difference = 0;  // volatile stops the compiler from adding an early exit
  for (size_t i = 0; i < len; i++) difference = difference | (a[i] ^ b[i]);
  return difference == 0;
}

}  // namespace wirelessupdate
