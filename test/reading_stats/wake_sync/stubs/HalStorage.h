// Host stub: the held-store storage stub plus the two reads the sync code uses.
#pragma once

#include "../../held/stubs/HalStorage.h"

#undef Storage

#include <string>

class WakeHalStorage : public HalStorage {
 public:
  static WakeHalStorage& getInstance() {
    static WakeHalStorage storage;
    return storage;
  }

  bool openFileForRead(const char*, const char* path, HalFile& file) {
    file = open(path);
    return static_cast<bool>(file);
  }
  bool openFileForRead(const char* module, const std::string& path, HalFile& file) {
    return openFileForRead(module, path.c_str(), file);
  }
  bool readFileToString(const char*, const std::string& path, const size_t cap, std::string& out) {
    HalFile file = open(path.c_str());
    if (!file || file.size() > cap) return false;
    out = fake::contents(path);
    return true;
  }
};

#define Storage WakeHalStorage::getInstance()
