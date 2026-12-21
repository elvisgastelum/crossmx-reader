// Host stub: the shared reading-stats storage stub plus rename, replaceFile and a power cut.
// replaceFile follows the firmware: the old file moves to <path>.bak, the temp file moves into place,
// then the .bak goes. Each step is its own mutation, so a cut can fall between them.
#pragma once

#define HalStorage HarnessHalStorage
#define HalFile HarnessHalFile
#include "../../harness/HalStorage.h"
#undef HalStorage
#undef HalFile
#undef Storage

#include <string>
#include <utility>

namespace fake {
// A power cut: after cutAfter more mutations (a write, truncate, create, remove, rename or one step of
// replaceFile) every later mutation fails and changes nothing, as if the process had died. The write
// that meets the cut lands half its bytes when cutHalf is set. -1 means no cut.
inline int cutAfter = -1;
inline bool cutHalf = false;
inline bool dead = false;
inline int mutations = 0;          // mutations tried since the last resetCut()
inline int mounts = 0;             // begin() calls
inline int replaces = 0;           // replaceFile calls since the last resetCut()
inline int failLogWrites = 0;      // the next writes to the session log fail
inline int failLogReadAfter = -1;  // session log reads fail once this many have succeeded; -1: never

inline void resetCut() {
  cutAfter = -1;
  cutHalf = false;
  dead = false;
  mutations = 0;
  replaces = 0;
  failLogWrites = 0;
  failLogReadAfter = -1;
}

// True when the mutation may go on. first is set for the one that meets the cut.
inline bool allow(bool* first = nullptr) {
  ++mutations;
  if (cutAfter < 0) return true;
  if (cutAfter > 0) {
    --cutAfter;
    return true;
  }
  if (first) *first = !dead;
  dead = true;
  return false;
}
}  // namespace fake

class HalFile : public HarnessHalFile {
 public:
  HalFile() = default;
  HalFile(HarnessHalFile&& other) : HarnessHalFile(std::move(other)) {}

  int read(void* out, const size_t size) {
    if (fake::failLogReadAfter >= 0 && path == "/.crosspoint/reading_sessions.jsonl") {
      if (fake::failLogReadAfter == 0) return -1;
      --fake::failLogReadAfter;
    }
    return HarnessHalFile::read(out, size);
  }
  size_t write(const uint8_t* data, const size_t size) {
    if (fake::failLogWrites > 0 && path == "/.crosspoint/reading_sessions.jsonl") {
      --fake::failLogWrites;
      return 0;
    }
    bool first = false;
    if (!fake::allow(&first)) {
      if (first && fake::cutHalf && size > 1) HarnessHalFile::write(data, size / 2);
      return 0;
    }
    return HarnessHalFile::write(data, size);
  }
  size_t write(const void* data, const size_t size) { return write(static_cast<const uint8_t*>(data), size); }
  bool truncate(const size_t size) { return fake::allow() && HarnessHalFile::truncate(size); }
};

class HalStorage : public HarnessHalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage storage;
    return storage;
  }

  bool begin() {
    ++fake::mounts;
    return true;
  }

  HalFile open(const char* path) { return HarnessHalStorage::open(path); }
  HalFile open(const char* path, const int flags) {
    const bool changes = ((flags & O_CREAT) && !exists(path)) || (flags & O_TRUNC);
    if (changes && !fake::allow()) return HalFile();
    return HarnessHalStorage::open(path, flags);
  }
  bool remove(const char* path) {
    if (!exists(path)) return false;
    return fake::allow() && HarnessHalStorage::remove(path);
  }
  bool rename(const char* from, const char* to) {
    const auto found = fake::files.find(from);
    // Like FAT, a rename onto an existing name fails.
    if (found == fake::files.end() || exists(to) || !fake::allow()) return false;
    const auto node = found->second;
    fake::files.erase(found);
    fake::files[to] = node;
    return true;
  }
  bool replaceFile(const char* tmpPath, const char* path) {
    ++fake::replaces;
    if (!exists(tmpPath)) return false;
    const std::string backup = std::string(path) + ".bak";
    if (exists(backup.c_str()) && !remove(backup.c_str())) return false;
    if (exists(path) && !rename(path, backup.c_str())) return false;
    if (!rename(tmpPath, path)) return false;
    remove(backup.c_str());
    return true;
  }
};

#define Storage HalStorage::getInstance()
