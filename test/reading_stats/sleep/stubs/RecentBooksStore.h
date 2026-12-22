// Host stand-in for src/RecentBooksStore.h: the recent books a test sets.
#pragma once
#include <string>
#include <vector>

struct RecentBook {
  std::string path;
  std::string title;
  std::string author;
  std::string coverBmpPath;
};

struct RecentBooksStore {
  std::vector<RecentBook> books;
  const std::vector<RecentBook>& getBooks() const { return books; }
  static RecentBooksStore& getInstance() {
    static RecentBooksStore store;
    return store;
  }
};

#define RECENT_BOOKS RecentBooksStore::getInstance()
