// Host stub: the storage of held/stubs, with the path of every open() noted. A test can then show that a file was
// never read. Only the calls the reading-stats code makes.
#pragma once
#include <string>
#include <vector>

#include "../../held/stubs/HalStorage.h"

#undef Storage

namespace fake {
inline std::vector<std::string> opened;  // every path passed to open(), in order
}  // namespace fake

class NotingStorage {
 public:
  static NotingStorage& getInstance() {
    static NotingStorage storage;
    return storage;
  }
  bool begin() { return HalStorage::getInstance().begin(); }
  bool exists(const char* path) const { return HalStorage::getInstance().exists(path); }
  bool mkdir(const char* path) { return HalStorage::getInstance().mkdir(path); }
  HalFile open(const char* path) {
    fake::opened.push_back(path);
    return HalStorage::getInstance().open(path);
  }
  HalFile open(const char* path, const int flags) {
    fake::opened.push_back(path);
    return HalStorage::getInstance().open(path, flags);
  }
  bool remove(const char* path) { return HalStorage::getInstance().remove(path); }
  bool rename(const char* from, const char* to) { return HalStorage::getInstance().rename(from, to); }
  bool replaceFile(const char* tmp, const char* path) { return HalStorage::getInstance().replaceFile(tmp, path); }
};

#define Storage NotingStorage::getInstance()
