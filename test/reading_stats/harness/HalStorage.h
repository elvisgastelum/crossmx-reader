// Host stub for reading-stats tests. In-memory filesystem.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

inline constexpr int O_RDONLY = 0, O_WRONLY = 1, O_CREAT = 2, O_TRUNC = 4, O_APPEND = 8, O_RDWR = 16;

namespace fake {

struct Node {
  bool directory = false;
  std::vector<uint8_t> bytes;
};

inline std::map<std::string, std::shared_ptr<Node>> files;
inline int failWrite = -1;   // fail the write after this many successful ones
inline int shortWrite = -1;  // cap the next write at this many bytes

inline bool fail(int& count) {
  if (count < 0) return false;
  if (count == 0) {
    count = -1;
    return true;
  }
  --count;
  return false;
}

inline void add(const std::string& path, const std::string& bytes = "") {
  auto node = std::make_shared<Node>();
  node->bytes.assign(bytes.begin(), bytes.end());
  files[path] = node;
}

inline std::string contents(const std::string& path) {
  const auto found = files.find(path);
  if (found == files.end()) return {};
  return std::string(found->second->bytes.begin(), found->second->bytes.end());
}

inline void reset() {
  files.clear();
  failWrite = -1;
  shortWrite = -1;
}

}  // namespace fake

class HalFile {
 public:
  std::shared_ptr<fake::Node> node;
  std::string path;
  size_t pos = 0;

  explicit operator bool() const { return bool(node); }
  bool close() {
    node.reset();
    return true;
  }
  size_t size() const { return node ? node->bytes.size() : 0; }
  size_t position() const { return pos; }
  bool seek(const size_t offset) {
    if (!node || offset > node->bytes.size()) return false;
    pos = offset;
    return true;
  }
  bool truncate(const size_t size) {
    if (!node || size > node->bytes.size()) return false;
    node->bytes.resize(size);
    pos = std::min(pos, size);
    return true;
  }
  int read(void* out, size_t size) {
    if (size == 0) return 0;
    if (!node) return -1;
    size = std::min(size, node->bytes.size() - std::min(pos, node->bytes.size()));
    std::memcpy(out, node->bytes.data() + std::min(pos, node->bytes.size()), size);
    pos += size;
    return static_cast<int>(size);
  }
  size_t write(const uint8_t* data, size_t size) {
    if (size == 0) return 0;
    if (!node || fake::fail(fake::failWrite)) return 0;
    if (fake::shortWrite >= 0) {
      size = std::min(size, static_cast<size_t>(fake::shortWrite));
      fake::shortWrite = -1;
    }
    node->bytes.resize(std::max(node->bytes.size(), pos + size));
    std::memcpy(node->bytes.data() + pos, data, size);
    pos += size;
    return size;
  }
  size_t write(const void* data, const size_t size) { return write(static_cast<const uint8_t*>(data), size); }
};

class HalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage storage;
    return storage;
  }

  bool exists(const char* path) const { return fake::files.count(path) != 0; }
  bool mkdir(const char* path) {
    if (!exists(path)) fake::add(path);
    fake::files[path]->directory = true;
    return true;
  }
  HalFile open(const char* path) {
    HalFile file;
    const auto found = fake::files.find(path);
    if (found != fake::files.end()) {
      file.node = found->second;
      file.path = found->first;
    }
    return file;
  }
  HalFile open(const char* path, const int flags) {
    if (!exists(path) && (flags & O_CREAT)) fake::add(path);
    auto file = open(path);
    if (file && (flags & O_TRUNC)) file.node->bytes.clear();
    if (file && (flags & O_APPEND)) file.pos = file.node->bytes.size();
    return file;
  }
  bool remove(const char* path) { return fake::files.erase(path) != 0; }
};

#define Storage HalStorage::getInstance()
