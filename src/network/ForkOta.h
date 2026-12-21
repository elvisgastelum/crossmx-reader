#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Update rules for crossmx stable releases. See "Releases" in docs/fork-upstream.md.
namespace crossmx_ota {

constexpr char latestReleaseUrl[] = "https://api.github.com/repos/elvisgastelum/crossmx-reader/releases/latest";

// Upstream major.minor.patch, then the fork revision (0 when missing).
struct Version {
  uint32_t parts[4] = {};
};

// Accepts exactly crossmx-vX.Y.Z or crossmx-vX.Y.Z.N. Dev builds, candidates
// and upstream versions have no place in this order, so they do not parse.
inline bool parseVersion(const char* text, Version& out) {
  constexpr char prefix[] = "crossmx-v";
  constexpr size_t prefixLen = sizeof(prefix) - 1;
  constexpr int maxDigits = 9;  // always fits uint32_t
  if (!text || std::strncmp(text, prefix, prefixLen) != 0) return false;

  const char* p = text + prefixLen;
  for (int part = 0; part < 4; part++) {
    uint32_t value = 0;
    int digits = 0;
    for (; *p >= '0' && *p <= '9'; p++) {
      if (++digits > maxDigits) return false;
      value = value * 10 + static_cast<uint32_t>(*p - '0');
    }
    if (digits == 0) return false;
    out.parts[part] = value;
    if (*p == '\0') return part >= 2;
    if (*p++ != '.') return false;
  }
  return false;
}

// True only when both are stable fork versions and candidate is strictly newer.
inline bool isNewerThan(const char* candidate, const char* current) {
  Version cand, cur;
  if (!parseVersion(candidate, cand) || !parseVersion(current, cur)) return false;
  for (int part = 0; part < 4; part++) {
    if (cand.parts[part] != cur.parts[part]) return cand.parts[part] > cur.parts[part];
  }
  return false;
}

// Fork assets are named <tag><suffix>.bin, for example crossmx-v2.1.0-x3-x4.bin.
inline void formatAssetName(char* out, size_t outSize, const char* tag, const char* suffix) {
  std::snprintf(out, outSize, "%s%s.bin", tag, suffix);
}

}  // namespace crossmx_ota
