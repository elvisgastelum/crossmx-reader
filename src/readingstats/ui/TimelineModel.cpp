#if CROSSMX_READING_STATS
#include "TimelineModel.h"

#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "FinishedBooksRows.h"
#include "PositionText.h"
#include "readingstats/DateFormat.h"

namespace readingstats {
namespace timeline {
namespace {

constexpr StrId kWeekdays[] = {
    StrId::STR_RS_WEEKDAY_1, StrId::STR_RS_WEEKDAY_2, StrId::STR_RS_WEEKDAY_3, StrId::STR_RS_WEEKDAY_4,
    StrId::STR_RS_WEEKDAY_5, StrId::STR_RS_WEEKDAY_6, StrId::STR_RS_WEEKDAY_7,
};

template <size_t N>
void shortDate(char (&out)[N], const int32_t day) {
  DateFormat::formatShortDate(out, N, static_cast<uint8_t>(finished::monthOfDay(day)),
                              static_cast<uint8_t>(finished::dayOfMonth(day)));
}

int32_t mondayOf(const int32_t day) { return day - StatsMath::weekday(day); }

}  // namespace

void formatTime(char* out, const size_t size, const uint32_t seconds) {
  const auto minutes = static_cast<unsigned>(seconds / 60);
  if (minutes >= 60) {
    snprintf(out, size, tr(STR_RS_TIME_HM), minutes / 60, minutes % 60);
  } else {
    snprintf(out, size, tr(STR_RS_TIME_M), minutes);
  }
}

void formatDetail(char* out, const size_t size, const TimelineStore::Entry& entry) {
  char time[kTimeBytes];
  formatTime(time, sizeof(time), entry.seconds);
  if (!entry.percentKnown()) {
    snprintf(out, size, "%s", time);
    return;
  }
  constexpr float kFull = StatsMath::PROGRESS_FULL_BP;
  const PositionText position(entry.fromBp / kFull, entry.toBp / kFull);
  char range[kDetailBytes - kTimeBytes];
  snprintf(range, sizeof(range), tr(STR_RS_RANGE), position.from, position.to);
  snprintf(out, size, "%s, %s", range, time);
}

void formatDayName(char* out, const size_t size, const int32_t day, const int32_t today) {
  char date[kDayNameBytes / 2];
  shortDate(date, day);
  snprintf(out, size, "%s, %s", day == today ? tr(STR_RS_TODAY) : I18N.get(kWeekdays[StatsMath::weekday(day)]), date);
}

void formatWeekRange(char* out, const size_t size, const int32_t monday) {
  char from[kRangeBytes / 3];
  char to[kRangeBytes / 3];
  shortDate(from, monday);
  shortDate(to, monday + 6);
  snprintf(out, size, tr(STR_RS_RANGE), from, to);
}

void formatSummary(char* out, const size_t size, const Summary& summary) {
  char time[kTimeBytes];
  char days[16];
  char books[16];
  formatTime(time, sizeof(time), summary.seconds);
  snprintf(days, sizeof(days), summary.days == 1 ? tr(STR_RS_ONE_DAY) : tr(STR_RS_DAYS),
           static_cast<unsigned>(summary.days));
  snprintf(books, sizeof(books), summary.books == 1 ? tr(STR_RS_ONE_BOOK) : tr(STR_RS_BOOKS),
           static_cast<unsigned>(summary.books));
  snprintf(out, size, "%s, %s, %s", time, days, books);
}

void Pager::open(const TimelineStore& store, const int32_t today, const int32_t heldFrom) {
  store_ = &store;
  today_ = today;
  heldFrom_ = heldFrom;
  heights_ = {};
  newestDay_ = std::max<int32_t>(today, store.entry(0).day);
  oldestDay_ = store.entry(store.size() - 1).day;
  if (today != StatsMath::NO_DAY) oldestDay_ = std::min(oldestDay_, today);
  loadWeek(mondayOf(newestDay_));
  split();
  showPage(0);
}

void Pager::loadWeek(const int32_t monday) {
  monday_ = monday;
  itemCount_ = 0;
  summary_ = {};
  uint64_t books = 0;
  static_assert(TimelineStore::MAX_BOOKS <= 64, "books is a bitmask");
  const int32_t oldest = std::max(monday, oldestDay_);
  size_t entry = 0;
  for (int32_t day = std::min(monday + 6, newestDay_); day >= oldest; day--) {
    const auto weekday = static_cast<uint8_t>(day - monday);
    while (entry < store_->size() && store_->entry(entry).day > day) entry++;
    if (entry == store_->size() || store_->entry(entry).day != day) {
      items_[itemCount_++] = {weekday, NO_BOOK};
      continue;
    }
    summary_.days++;
    for (; entry < store_->size() && store_->entry(entry).day == day; entry++) {
      items_[itemCount_++] = {weekday, static_cast<uint8_t>(entry)};
      const TimelineStore::Entry& read = store_->entry(entry);
      summary_.seconds += read.seconds;
      const uint64_t bit = uint64_t{1} << read.book;
      if ((books & bit) == 0) summary_.books++;
      books |= bit;
    }
  }
}

void Pager::split() {
  const int room = heights_.page - (showsCut() ? heights_.cutNote : 0);
  pages_ = 1;
  starts_[0] = 0;
  int used = 0;
  for (int i = 0; i < itemCount_; i++) {
    const int own = items_[i].isBook() ? heights_.book : heights_.emptyDay;
    int height = own + (items_[i].isBook() && startsDay(i) ? heights_.day : 0);
    if (used > 0 && used + height > room) {
      starts_[pages_++] = static_cast<uint8_t>(i);
      used = 0;
      height = own + (items_[i].isBook() ? heights_.day : 0);
    }
    used += height;
  }
}

void Pager::layout(const Heights& heights) {
  if (heights == heights_) return;
  const bool firstLayout = heights_ == Heights{};
  const int kept = selected_ >= 0 ? selected_ : first();
  const int selected = selected_;
  heights_ = heights;
  split();
  if (firstLayout) {
    showPage(0);
    return;
  }
  int page = pages_ - 1;
  while (starts_[page] > kept) page--;
  showPage(page);
  if (selected >= 0) selected_ = static_cast<int16_t>(selected);
}

void Pager::showPage(const int page) {
  page_ = static_cast<uint8_t>(page);
  selected_ = static_cast<int16_t>(firstBook());
}

int Pager::firstBook() const {
  for (int i = first(); i < last(); i++) {
    if (items_[i].isBook()) return i;
  }
  return -1;
}

int Pager::lastBook() const {
  for (int i = last() - 1; i >= first(); i--) {
    if (items_[i].isBook()) return i;
  }
  return -1;
}

int Pager::neighbour(const bool older) const {
  if (selected_ < 0) return -1;
  const int direction = older ? 1 : -1;
  for (int i = selected_ + direction; i >= first() && i < last(); i += direction) {
    if (items_[i].isBook()) return i;
  }
  return -1;
}

bool Pager::canFlip(const bool older) const {
  return older ? page_ + 1 < pages_ || monday_ > oldestDay_ : page_ > 0 || monday_ + 6 < newestDay_;
}

bool Pager::flip(const bool older) {
  if (!canFlip(older)) return false;
  if (older && page_ + 1 < pages_) {
    showPage(page_ + 1);
  } else if (!older && page_ > 0) {
    showPage(page_ - 1);
  } else {
    loadWeek(monday_ + (older ? -7 : 7));
    split();
    showPage(older ? 0 : pages_ - 1);
  }
  return true;
}

bool Pager::step(const bool older) {
  const int next = neighbour(older);
  if (next >= 0) {
    selected_ = static_cast<int16_t>(next);
    return true;
  }
  if (!flip(older)) return false;
  if (!older) selected_ = static_cast<int16_t>(lastBook());
  return true;
}

bool Pager::select(const int item) {
  if (item < first() || item >= last() || !items_[item].isBook()) return false;
  selected_ = static_cast<int16_t>(item);
  return true;
}

int Pager::height(const int index) const {
  if (!items_[index].isBook()) return heights_.emptyDay;
  return heights_.book + (showsDay(index) ? heights_.day : 0);
}

uint32_t Pager::daySeconds(const int index) const {
  uint32_t seconds = 0;
  for (int i = 0; i < itemCount_; i++) {
    if (items_[i].weekday == items_[index].weekday && items_[i].isBook()) {
      seconds += store_->entry(items_[i].entry).seconds;
    }
  }
  return seconds;
}

bool Pager::showsCut() const {
  const int32_t cut = store_->cutDay();
  return cut != StatsMath::NO_DAY && (cut >= monday_ || monday_ <= oldestDay_);
}

bool Pager::isUnknown(const int index) const {
  if (items_[index].isBook()) return false;
  const int32_t cut = store_->cutDay();
  return (cut != StatsMath::NO_DAY && day(index) <= cut) || (heldFrom_ != StatsMath::NO_DAY && day(index) >= heldFrom_);
}

}  // namespace timeline
}  // namespace readingstats
#endif
