// Host stub: the shared reading-stats storage stub plus replaceFile, which the
// stats cache uses to move its temp file over the old one.
#pragma once

#define HalStorage HarnessHalStorage
#define HalFile HarnessHalFile
#include "../../harness/HalStorage.h"
#undef HalStorage
#undef HalFile
#undef Storage

#include <cstring>

namespace fake {
inline bool failReplace = false;      // the next replaceFile fails, leaving both files
inline int sidecarOpens = 0;          // opens of the page sidecar since the last reset
inline size_t sidecarBytesRead = 0;   // bytes read from the page sidecar since the last reset
inline bool failSidecarOpen = false;  // the next open of the page sidecar returns a closed file
}  // namespace fake

// The harness file plus a count of the bytes read from the page sidecar.
class HalFile : public HarnessHalFile {
 public:
  HalFile() = default;
  HalFile(HarnessHalFile&& other) : HarnessHalFile(std::move(other)) {}

  int read(void* out, const size_t size) {
    const int count = HarnessHalFile::read(out, size);
    if (count > 0 && path == "/.crosspoint/reading_pages.bin") fake::sidecarBytesRead += static_cast<size_t>(count);
    return count;
  }
};

class HalStorage : public HarnessHalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage storage;
    return storage;
  }

  HalFile open(const char* path) {
    if (countSidecar(path)) return HalFile();
    return HarnessHalStorage::open(path);
  }
  HalFile open(const char* path, const int flags) {
    if (countSidecar(path)) return HalFile();
    return HarnessHalStorage::open(path, flags);
  }

  bool replaceFile(const char* tmpPath, const char* path) {
    if (fake::failReplace) {
      fake::failReplace = false;
      return false;
    }
    const auto found = fake::files.find(tmpPath);
    if (found == fake::files.end()) return false;
    const auto node = found->second;
    fake::files.erase(found);
    fake::files[path] = node;
    return true;
  }

 private:
  // Counts a sidecar open; true when this open must fail.
  static bool countSidecar(const char* path) {
    if (std::strcmp(path, "/.crosspoint/reading_pages.bin") != 0) return false;
    ++fake::sidecarOpens;
    const bool fail = fake::failSidecarOpen;
    fake::failSidecarOpen = false;
    return fail;
  }
};

#define Storage HalStorage::getInstance()
