// Host stub: a reversible "o:" prefix instead of the MAC-keyed XOR and base64.
#pragma once
#include <Arduino.h>

#include <cstddef>
#include <string>

namespace obfuscation {

inline String obfuscateToBase64(const std::string& plaintext) { return String(("o:" + plaintext).c_str()); }

inline std::string deobfuscateFromBase64(const char* encoded, size_t maxDecodedLength, bool* ok, bool* tooLong) {
  const std::string text = encoded ? encoded : "";
  const bool valid = text.rfind("o:", 0) == 0;
  if (ok) *ok = valid;
  if (tooLong) *tooLong = false;
  if (!valid) return "";
  std::string plain = text.substr(2);
  if (plain.size() > maxDecodedLength) {
    if (tooLong) *tooLong = true;
    return "";
  }
  return plain;
}

inline std::string deobfuscateFromBase64(const char* encoded, bool* ok = nullptr) {
  return deobfuscateFromBase64(encoded, static_cast<size_t>(-1), ok, nullptr);
}

}  // namespace obfuscation
