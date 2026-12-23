#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

#include "readingstats/TimelineStore.h"

// Text and pages of the Timeline screen. Pure: no file, clock, renderer or heap access.
namespace readingstats {
namespace timeline {

// Short dates ("Dec 21") take at most half of kDayNameBytes and a third of kRangeBytes.
constexpr size_t kDayNameBytes = 32;
constexpr size_t kRangeBytes = 48;
constexpr size_t kTimeBytes = 24;
constexpr size_t kDetailBytes = 56;
constexpr size_t kSummaryBytes = 64;

// "42 min", or "4 h 27 min" from one hour up. Whole minutes, rounded down.
void formatTime(char* out, size_t size, uint32_t seconds);
// "38% to 44%, 42 min", or the time alone while the percent is unknown.
void formatDetail(char* out, size_t size, const TimelineStore::Entry& entry);
// "Mo, Dec 21", or "Today, Dec 22" on today.
void formatDayName(char* out, size_t size, int32_t day, int32_t today);
// "Dec 21 to Dec 27": the week that starts on monday.
void formatWeekRange(char* out, size_t size, int32_t monday);

struct Summary {
  uint32_t seconds = 0;
  uint8_t days = 0;  // with reading
  uint8_t books = 0;
};
// "4 h 27 min, 6 days, 3 books"
void formatSummary(char* out, size_t size, const Summary& summary);

// Pixel heights the pages are made of.
struct Heights {
  int page = 0;      // for days and books, without cutNote
  int day = 0;       // name and total of a day with reading
  int book = 0;      // title and detail
  int emptyDay = 0;  // the one line of a day without reading
  int cutNote = 0;   // taken from page in the weeks that show the note
  bool operator==(const Heights&) const = default;
};

// The journal one Monday-first week at a time, newest first, with the summary of that week. A week starts a new page
// and takes more pages when it is too tall. A page that starts inside a day repeats the day's name.
//
// The days run from today, or a newer day that has reading, to the oldest day with reading.
// Holds no text: about 0.8 KB, and the store must outlive it.
class Pager {
 public:
  static constexpr uint8_t NO_BOOK = UINT8_MAX;
  // One book of a day, or a day without reading.
  struct Item {
    uint8_t weekday;  // 0 is Monday
    uint8_t entry;    // index in the store, or NO_BOOK
    bool isBook() const { return entry != NO_BOOK; }
  };
  static constexpr size_t MAX_ITEMS = TimelineStore::MAX_ENTRIES + 7;
  static_assert(TimelineStore::MAX_ENTRIES <= NO_BOOK && MAX_ITEMS <= UINT8_MAX);

  // Shows the newest week. The store must hold at least one entry. heldFrom: from this day on, reading that is not in
  // the store may exist (localStats::oldestUndatedDay()).
  void open(const TimelineStore& store, int32_t today, int32_t heldFrom = StatsMath::NO_DAY);
  // Splits the week into pages. The first call shows the first page; later, new heights keep the selected book, else
  // the first item, on the page shown.
  void layout(const Heights& heights);

  // Step to the next older (true) or newer book; past the last one of the page, to the next page, which can have no
  // book. False at the end of the journal.
  bool step(bool older);
  // Step a whole page, and select its first book.
  bool flip(bool older);
  bool canFlip(bool older) const;
  bool canStep(bool older) const { return neighbour(older) >= 0 || canFlip(older); }
  // Selects an item of the page. False when it is no book.
  bool select(int item);

  // The items first() .. last() - 1 are on the page.
  int first() const { return starts_[page_]; }
  int last() const { return page_ + 1 < pages_ ? starts_[page_ + 1] : itemCount_; }
  const Item& item(const int index) const { return items_[index]; }
  int32_t day(const int index) const { return monday_ + items_[index].weekday; }
  // The item has the line with the day's name above its book.
  bool showsDay(const int index) const { return index == first() || startsDay(index); }
  int height(int index) const;
  int selected() const { return selected_; }  // -1 when the page has no book
  // Seconds of all books of the item's day, also those on another page.
  uint32_t daySeconds(int index) const;

  int32_t today() const { return today_; }
  int32_t monday() const { return monday_; }
  const Summary& summary() const { return summary_; }
  // The week holds or borders days that are not whole (TimelineStore::cutDay()).
  bool showsCut() const;
  // Nothing is stored for the day, but it is not known to be a day without reading.
  bool isUnknown(int index) const;

 private:
  void loadWeek(int32_t monday);
  void split();
  void showPage(int page);
  bool startsDay(int index) const { return index == 0 || items_[index].weekday != items_[index - 1].weekday; }
  int neighbour(bool older) const;  // the next book of the page, or -1
  int firstBook() const;
  int lastBook() const;

  const TimelineStore* store_ = nullptr;
  int32_t today_ = StatsMath::NO_DAY;
  int32_t heldFrom_ = StatsMath::NO_DAY;
  int32_t newestDay_ = 0;
  int32_t oldestDay_ = 0;
  int32_t monday_ = 0;
  Heights heights_;
  Summary summary_;
  int16_t selected_ = -1;
  uint8_t itemCount_ = 0;
  uint8_t pages_ = 1;
  uint8_t page_ = 0;
  Item items_[MAX_ITEMS] = {};
  uint8_t starts_[MAX_ITEMS] = {};
};

}  // namespace timeline
}  // namespace readingstats
#endif
