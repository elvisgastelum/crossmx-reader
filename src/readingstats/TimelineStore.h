#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <memory>

#include "SessionLogReader.h"
#include "StatsMath.h"
#include "sync/StatsParsers.h"

// The last 12 weeks of reading, one entry per day and book, newest day first.
//
// This reader's days, minutes and percent come from the session log (SessionLogReader), dated as
// StatsMath dates them. The other readers' days come from the server data cache
// (StatsPull::readDeviceDays), so it works offline; a day without this reader has no percent. The
// store only reads: it writes no file and sends nothing. Held sessions (no date yet) are not in it.
//
// Memory: one block of sizeof(TimelineStore), at most MAX_BYTES, for as long as the caller holds it.
// Load it when the screen opens and free it on exit, and before a sync starts from that screen: sync
// needs 40 KB free for TLS (SyncRequest::ready).
//
// When a cap is reached the oldest day goes first, whole; one day that fills a cap alone keeps its first
// entries. cutDay() names the newest day this touched: every later day is whole, unless othersCut().
// When the server's reader list or a reader's book list is cut, the other stats screens show this reader
// alone; the timeline shows what is cached and says so with othersCut().
class TimelineStore {
 public:
  static constexpr size_t DAYS = StatsMath::CALENDAR_DAYS;  // 84
  // Almost 3 books a day over the whole window. 10 bytes each.
  static constexpr size_t MAX_ENTRIES = 240;
  // Distinct books, 80 bytes each: a book is stored once however many days it has.
  static constexpr size_t MAX_BOOKS = 48;
  static constexpr size_t MAX_BYTES = 6400;
  // Blocks of load(): the store, and one other reader's rows and days (about 7.7 KB in two) until it
  // returns. A few short strings and the log's line buffer come on top.
  static constexpr size_t LOAD_PEAK_BYTES = MAX_BYTES + 7680;
  static constexpr size_t DOC_BYTES = SessionLogReader::DOC_ID_LENGTH / 2;
  static constexpr size_t TITLE_SIZE = statsParsers::BOOK_TITLE_SIZE;
  static constexpr uint16_t UNKNOWN_BP = UINT16_MAX;

  struct Entry {
    uint16_t day;      // days since 2000-01-01
    uint16_t seconds;  // all readers together, capped at UINT16_MAX (about 18 hours)
    uint16_t fromBp;   // lowest start and highest end of this reader's sessions that day;
    uint16_t toBp;     // both UNKNOWN_BP when only other readers read it
    uint8_t book;      // for title() and document()
    bool finished;     // the first day in the store with a session that finished the book
                       // (StatsMath::sessionFinishes); a finish before the window or on a dropped day may not show

    uint32_t minutes() const { return seconds / 60u; }
    bool percentKnown() const { return fromBp != UNKNOWN_BP; }
  };

  // today: localStats::today(). Keeps the DAYS days that end today, and tomorrow for a reader in an
  // earlier time zone. With NO_DAY the window ends at the newest day added.
  explicit TimelineStore(int32_t today) : today_(today) {}

  // Reads the log and the cache. nullptr when memory is short or the log cannot be read. Without a
  // server cache it holds this reader's days alone.
  static std::unique_ptr<TimelineStore> load(int32_t today);

  // The two sources of load(), for tests. An undated session adds nothing.
  void addSession(const SessionLogReader::Session& session);
  // days must belong to the rows of the same device.
  void addDevice(const statsParsers::DeviceBooks& rows, const statsParsers::DeviceDays& days);

  size_t size() const { return entryCount_; }
  // Newest day first. In one day, this reader's books come first.
  const Entry& entry(const size_t index) const { return entries_[index]; }
  // Empty when no reader knows one. A cut title ends with "…".
  const char* title(const Entry& entry) const { return books_[entry.book].title; }
  // The document hash, 32 lower-case hex characters.
  void document(const Entry& entry, char (&out)[SessionLogReader::DOC_ID_LENGTH + 1]) const;

  // The newest day inside the window that is not whole, because a cap here or in the server cache was
  // reached. NO_DAY when every day is whole.
  int32_t cutDay() const;
  // Some reading of another reader is missing, on days nobody can tell: the server lists more readers or
  // books than the cache keeps, a listed reader has no cached books, or its clock was wrong.
  bool othersCut() const { return othersCut_; }
  bool truncated() const { return cutDay() != StatsMath::NO_DAY || othersCut_; }

 private:
  struct Book {
    uint8_t doc[DOC_BYTES];
    char title[TITLE_SIZE];
  };

  void loadOthers();
  bool inWindow(int32_t day) const;
  Entry* add(int32_t day, const uint8_t (&doc)[DOC_BYTES], uint32_t seconds);
  int findBook(const uint8_t (&doc)[DOC_BYTES]) const;
  int freeBook() const;
  void markFinished(Entry& entry);
  static void setTitle(Book& book, const char* title);

  int32_t today_;
  int32_t cutDay_ = StatsMath::NO_DAY;        // left out here: no entry is added at or before it
  int32_t sourceCutDay_ = StatsMath::NO_DAY;  // left out of the server cache, for one reader at least
  uint16_t entryCount_ = 0;
  uint8_t bookCount_ = 0;
  bool othersCut_ = false;
  Entry entries_[MAX_ENTRIES] = {};  // by day, newest first
  Book books_[MAX_BOOKS] = {};       // a book no entry uses is free
};
static_assert(sizeof(TimelineStore) <= TimelineStore::MAX_BYTES);

#endif
