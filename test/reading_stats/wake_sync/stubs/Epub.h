// Host stub: a book the test describes. load() answers fake_epub::loads and may run a hook, for something that
// happens while the book loads (the heap shrinking).
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace fake_epub {
inline bool loads = true;
inline std::string cachePath = "/.crosspoint/epub_1";
inline int spineCount = 10;
inline std::string title = "Book";
inline std::string author = "Author";
inline int loadCalls = 0;
inline std::function<void()> onLoad;

inline void reset() {
  loads = true;
  cachePath = "/.crosspoint/epub_1";
  spineCount = 10;
  title = "Book";
  author = "Author";
  loadCalls = 0;
  onLoad = nullptr;
}
}  // namespace fake_epub

class Epub {
 public:
  struct SyncMetadata {
    std::string isbn;
    std::string asin;
    std::string series;
    std::optional<float> seriesIndex;
  };

  Epub(std::string filepath, const std::string&) : path(std::move(filepath)) {}
  bool load(bool = true, bool = false) {
    ++fake_epub::loadCalls;
    if (fake_epub::onLoad) fake_epub::onLoad();
    return fake_epub::loads;
  }
  bool loadSyncMetadata(SyncMetadata&) { return false; }
  void setupCacheDir() const {}
  const std::string& getCachePath() const { return fake_epub::cachePath; }
  const std::string& getPath() const { return path; }
  const std::string& getTitle() const { return fake_epub::title; }
  const std::string& getAuthor() const { return fake_epub::author; }
  int getSpineItemsCount() const { return fake_epub::spineCount; }

 private:
  std::string path;
};
