// Host stub: an in-memory SD card with the calls PersistableStore uses.
#pragma once
#include <Arduino.h>

#include <map>
#include <string>

namespace fake {
inline std::map<std::string, std::string> files;
}

class HalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage storage;
    return storage;
  }
  bool exists(const char* path) const { return fake::files.count(path) != 0; }
  bool mkdir(const char*) { return true; }
  String readFile(const char* path) const {
    const auto found = fake::files.find(path);
    return found == fake::files.end() ? String() : String(found->second);
  }
  bool writeFile(const char* path, const String& content) {
    fake::files[path] = content.c_str();
    return true;
  }
};

#define Storage HalStorage::getInstance()
