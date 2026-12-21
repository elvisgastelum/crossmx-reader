#pragma once

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include <string>

// Paths no web request (file manager, plugin endpoints) or plugin manifest may
// read or write. The credential stores' passwords are obfuscated with a device
// key, so the files must stay on the device; they mirror the getFilePath() of
// WifiCredentialStore, OpdsServerStore and KOReaderCredentialStore. Prefix
// match from the card root, so temp/backup siblings and everything below a
// directory are covered too.
namespace protectedpaths {

// Firmware images wait here between their check and the install. Only the
// wireless-update route may write it, so an image cannot be swapped once checked.
inline constexpr const char* FW_STAGE_DIR = "/.crosspoint/fwstage";

inline constexpr const char* SENSITIVE_FILES[] = {"/.crosspoint/wifi.json", "/.crosspoint/opds.json",
                                                  "/.crosspoint/koreader.json", FW_STAGE_DIR};

// SdFat also opens a name by its generated 8.3 alias (".crosspoint" is
// CROSSP~1), which no spelling check can map back to the long name.
inline bool isShortAlias(const char* first, const char* last) {
  const char* tilde = static_cast<const char*>(memchr(first, '~', static_cast<size_t>(last - first)));
  if (!tilde || tilde + 1 >= last) return false;
  const char* dot = static_cast<const char*>(memchr(first, '.', static_cast<size_t>(last - first)));
  const size_t base = static_cast<size_t>((dot ? dot : last) - first);
  const size_t ext = dot ? static_cast<size_t>(last - dot - 1) : 0;
  // "~1", or three characters, "~" and four hex digits when SdFat finds "~1" taken.
  const auto isHex = [](char c) { return isxdigit(static_cast<unsigned char>(c)) != 0; };
  const bool hashed =
      base == 8 && tilde == first + 3 && isHex(tilde[1]) && isHex(tilde[2]) && isHex(tilde[3]) && isHex(tilde[4]);
  if (!hashed && (tilde[1] < '0' || tilde[1] > '9')) return false;
  return base <= 8 && ext <= 3;
}

// The path SdFat would open, without "//", "/./" and "..", which would otherwise
// dodge the prefix match. `alias` tells whether a short alias could hide a store.
inline std::string canonicalPath(const char* path, bool& alias) {
  alias = false;
  std::string canon;
  canon.reserve(strlen(path) + 1);
  int depth = 0;
  for (const char* seg = path; *seg;) {
    while (*seg == '/') seg++;
    const char* end = strchr(seg, '/');
    const size_t len = end ? static_cast<size_t>(end - seg) : strlen(seg);
    if (len == 2 && seg[0] == '.' && seg[1] == '.') {
      const size_t slash = canon.rfind('/');
      canon.erase(slash == std::string::npos ? 0 : slash);
      if (depth > 0) depth--;
    } else {
      // SdFat skips leading spaces and drops trailing dots and spaces when it
      // opens a name, so compare the name it would actually open.
      const char* first = seg;
      const char* last = seg + len;
      while (first < last && *first == ' ') first++;
      while (last > first && (last[-1] == '.' || last[-1] == ' ')) last--;
      // Every entry above is two levels deep: an alias further down is either
      // inside a protected directory, which the prefix covers, or harmless.
      if (depth < 2 && isShortAlias(first, last)) alias = true;
      if (first < last) {
        canon += '/';
        canon.append(first, static_cast<size_t>(last - first));
        depth++;
      }
    }
    seg += len;
  }
  return canon;
}

inline bool hasSensitivePrefix(const std::string& canon) {
  for (const char* file : SENSITIVE_FILES) {
    // FAT names are case-insensitive.
    if (strncasecmp(canon.c_str(), file, strlen(file)) == 0) return true;
  }
  return false;
}

inline bool isSensitivePath(const char* path) {
  bool alias;
  const std::string canon = canonicalPath(path, alias);
  return alias || hasSensitivePrefix(canon);
}

// A directory above a protected path. Renaming or replacing it would move the
// protected path out of reach of the checks.
inline bool containsSensitivePath(const char* path) {
  bool alias;
  const std::string canon = canonicalPath(path, alias);
  for (const char* file : SENSITIVE_FILES) {
    if (strncasecmp(canon.c_str(), file, canon.size()) == 0 && file[canon.size()] == '/') return true;
  }
  return false;
}

// For an entry read from a directory: its long name is known, so a real file
// that only looks like an alias ("REPORT~1.PDF") stays in the list.
inline bool isHiddenFromListing(const char* path) {
  bool alias;
  return hasSensitivePrefix(canonicalPath(path, alias));
}

// A plugin-supplied path (web request or device.json): absolute, no parent
// refs, neither a protected path nor a directory above one.
inline bool isPluginPath(const std::string& p) {
  return p.size() > 1 && p[0] == '/' && p.find("..") == std::string::npos && !isSensitivePath(p.c_str()) &&
         !containsSensitivePath(p.c_str());
}

}  // namespace protectedpaths
