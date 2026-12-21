// Host stub: the held-store storage stub (with its power cut) plus the reads and writes the sync code uses.
// HalFile gets the flush() of the real file; every later use of the name HalFile is this class.
#pragma once

#include "../../held/stubs/HalStorage.h"

#undef Storage

#include <string>
#include <utility>

class WakeHalFile : public HalFile {
 public:
  WakeHalFile() = default;
  WakeHalFile(HalFile&& other) : HalFile(std::move(other)) {}
  void flush() {}
};

class WakeHalStorage : public HalStorage {
 public:
  static WakeHalStorage& getInstance() {
    static WakeHalStorage storage;
    return storage;
  }

  WakeHalFile open(const char* path) { return HalStorage::open(path); }
  WakeHalFile open(const char* path, const int flags) { return HalStorage::open(path, flags); }

  bool openFileForRead(const char*, const char* path, WakeHalFile& file) {
    file = open(path);
    return static_cast<bool>(file);
  }
  bool openFileForRead(const char* module, const std::string& path, WakeHalFile& file) {
    return openFileForRead(module, path.c_str(), file);
  }
  // Creates or truncates; a power cut can stop it, as for any other mutation.
  bool openFileForWrite(const char*, const char* path, WakeHalFile& file) {
    file = open(path, O_WRONLY | O_CREAT | O_TRUNC);
    return static_cast<bool>(file);
  }
  bool openFileForWrite(const char* module, const std::string& path, WakeHalFile& file) {
    return openFileForWrite(module, path.c_str(), file);
  }
  bool readFileToString(const char*, const std::string& path, const size_t cap, std::string& out) {
    WakeHalFile file = open(path.c_str());
    if (!file || file.size() > cap) return false;
    out = fake::contents(path);
    return true;
  }
};

#define HalFile WakeHalFile
#define Storage WakeHalStorage::getInstance()
