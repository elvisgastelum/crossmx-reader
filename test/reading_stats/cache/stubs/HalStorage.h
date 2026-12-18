// Host stub: the shared reading-stats storage stub plus replaceFile, which the
// stats cache uses to move its temp file over the old one.
#pragma once

#define HalStorage HarnessHalStorage
#include "../../harness/HalStorage.h"
#undef HalStorage
#undef Storage

namespace fake {
inline bool failReplace = false;  // the next replaceFile fails, leaving both files
}

class HalStorage : public HarnessHalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage storage;
    return storage;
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
};

#define Storage HalStorage::getInstance()
