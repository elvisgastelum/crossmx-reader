// Host stub: only needs to link; this test never reads the Basic header.
#pragma once
#include <Arduino.h>

namespace base64 {
inline String encode(const char* data) { return String(data); }
}  // namespace base64
