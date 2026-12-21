#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "Protocol.h"

// Key derivation and upload proof of docs/wireless-update.md. The caller passes the device secret in.
namespace wirelessupdate {

// SHA-256 backend. False means the hash failed and `out` must not be used.
using Sha256Fn = bool (*)(const uint8_t* data, size_t len, uint8_t (&out)[HASH_SIZE]);

#ifdef ESP_PLATFORM
bool wolfsslSha256(const uint8_t* data, size_t len, uint8_t (&out)[HASH_SIZE]);
#endif

// What a proof vouches for. `board` is borrowed and must outlive the claim.
struct UploadClaim {
  uint8_t nonce[NONCE_SIZE];
  uint8_t fileSha256[HASH_SIZE];
  uint64_t size;
  std::string_view board;
};

// HMAC-SHA256(secret, computerId). False when the id length is outside the limits or the hash fails.
bool deriveComputerKey(Sha256Fn sha256, const uint8_t (&secret)[HASH_SIZE], std::string_view computerId,
                       uint8_t (&key)[HASH_SIZE]);

// HMAC-SHA256(key, nonce || fileSha256 || size || board length || board).
// False when the board is empty or too long or the hash fails.
bool computeProof(Sha256Fn sha256, const uint8_t (&key)[HASH_SIZE], const UploadClaim& claim,
                  uint8_t (&proof)[HASH_SIZE]);

// False on any mismatch or failure.
bool verifyProof(Sha256Fn sha256, const uint8_t (&key)[HASH_SIZE], const UploadClaim& claim,
                 const uint8_t (&proof)[HASH_SIZE]);

// Time depends on `len` only, never on where the bytes differ.
bool constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len);

}  // namespace wirelessupdate
