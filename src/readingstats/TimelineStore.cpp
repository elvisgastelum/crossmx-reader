#if CROSSMX_READING_STATS

#include "TimelineStore.h"

#include <Logging.h>
#include <Memory.h>
#include <Utf8.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "StatsSource.h"
#include "sync/StatsDeviceId.h"
#include "sync/StatsPull.h"

namespace {
using StatsMath::NO_DAY;

constexpr auto WINDOW = static_cast<int32_t>(TimelineStore::DAYS);
static_assert(TimelineStore::MAX_BOOKS <= UINT8_MAX);

struct OthersInfo {
  statsParsers::Summary summary;
  statsParsers::DeviceDays days;
};
static_assert(sizeof(statsParsers::DeviceBooks) + sizeof(OthersInfo) <=
              TimelineStore::LOAD_PEAK_BYTES - TimelineStore::MAX_BYTES);

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// False when text is not 32 hex characters.
bool parseDocument(const char* text, uint8_t (&out)[TimelineStore::DOC_BYTES]) {
  for (uint8_t& byte : out) {
    const int high = hexValue(text[0]);
    const int low = high < 0 ? -1 : hexValue(text[1]);
    if (low < 0) return false;
    byte = static_cast<uint8_t>(high << 4 | low);
    text += 2;
  }
  return *text == '\0';
}
}  // namespace

std::unique_ptr<TimelineStore> TimelineStore::load(const int32_t today) {
  auto store = makeUniqueNoThrow<TimelineStore>(today);
  if (!store) {
    LOG_ERR("RST", "No memory for the timeline");
    return nullptr;
  }
  {
    SessionLogReader log;
    SessionLogReader::Session session;
    if (!log.open(0)) return nullptr;
    while (log.next(session)) store->addSession(session);
    if (log.failed()) return nullptr;
  }
  store->loadOthers();
  // Last: a session's or a row's title goes before one from the progress list.
  StatsPull::forEachBookTitle(
      [](const statsParsers::BookTitle& found, void* context) {
        auto& self = *static_cast<TimelineStore*>(context);
        uint8_t doc[DOC_BYTES];
        const int book = parseDocument(found.document, doc) ? self.findBook(doc) : -1;
        if (book >= 0 && self.books_[book].title[0] == '\0') setTitle(self.books_[book], found.title);
      },
      store.get());
  return store;
}

void TimelineStore::loadOthers() {
  StatsPull::Info info;
  if (!StatsPull::loadInfo(info) || !info.hasSummary) return;
  // Two blocks: together they would need more memory in one piece than the store itself.
  const auto rows = makeUniqueNoThrow<statsParsers::DeviceBooks>();
  const auto other = makeUniqueNoThrow<OthersInfo>();
  if (!rows || !other || !StatsPull::loadSummary(other->summary)) {
    LOG_ERR("RST", "Timeline without the other readers");
    othersCut_ = true;
    return;
  }
  if (!StatsSource::wholeDeviceList(other->summary, info.devicesSkipped)) othersCut_ = true;
  const std::string ownId = statsDeviceId::get();
  static_assert(statsParsers::MAX_DEVICES <= 32, "added is a uint32 bitmask");
  uint32_t added = 0;  // bit N: summary.devices[N]
  for (size_t i = 0; i < info.deviceBookCount; i++) {
    if (!StatsPull::readDeviceBooks(i, *rows) || !StatsPull::readDeviceDays(i, other->days)) continue;
    // Never this reader or the shared session id, and each one once.
    const int slot = StatsSource::countedSlot(other->summary, rows->deviceId, ownId.c_str());
    if (slot < 0 || (added >> slot) & 1u) continue;
    added |= 1u << slot;
    addDevice(*rows, other->days);
  }
  for (size_t i = 0; i < other->summary.deviceCount; i++) {
    const int slot = StatsSource::countedSlot(other->summary, other->summary.devices[i].id, ownId.c_str());
    if (slot >= 0 && !((added >> slot) & 1u)) othersCut_ = true;  // its books were never fetched or do not read
  }
}

void TimelineStore::addSession(const SessionLogReader::Session& session) {
  uint8_t doc[DOC_BYTES];
  if (!parseDocument(session.doc, doc)) return;
  Entry* const entry = add(StatsMath::localDay(session.start, session.utcOffsetMinutes), doc, session.seconds);
  if (entry == nullptr) return;
  entry->toBp = entry->percentKnown() ? std::max(entry->toBp, session.toBp) : session.toBp;
  entry->fromBp = std::min(entry->fromBp, session.fromBp);  // UNKNOWN_BP is above every percent
  if (StatsMath::sessionFinishes(session.fromBp, session.toBp)) markFinished(*entry);
  if (session.title[0] != '\0') setTitle(books_[entry->book], session.title);
}

void TimelineStore::addDevice(const statsParsers::DeviceBooks& rows, const statsParsers::DeviceDays& days) {
  // A clock ahead of today can have pushed real days out of its window.
  if (rows.cut || (today_ != NO_DAY && days.newestDay > today_ + 1)) othersCut_ = true;
  if (strcmp(rows.deviceId, days.deviceId) != 0) {
    othersCut_ = true;
    return;
  }
  if (inWindow(days.cutDay)) sourceCutDay_ = std::max(sourceCutDay_, days.cutDay);
  for (size_t i = 0; i < days.count && i < statsParsers::MAX_DEVICE_DAYS; i++) {
    const statsParsers::DeviceDay& day = days.days[i];
    if (day.book >= rows.count) continue;
    const statsParsers::DeviceBook& row = rows.books[day.book];
    uint8_t doc[DOC_BYTES];
    if (!parseDocument(row.document, doc)) {
      othersCut_ = true;  // not a hash a CrossPoint reader makes
      continue;
    }
    const Entry* const entry = add(days.newestDay - day.ago, doc, day.seconds);
    if (entry != nullptr && title(*entry)[0] == '\0') setTitle(books_[entry->book], row.title);
  }
}

TimelineStore::Entry* TimelineStore::add(const int32_t day, const uint8_t (&doc)[DOC_BYTES], const uint32_t seconds) {
  if (seconds == 0 || !inWindow(day)) return nullptr;
  int book = findBook(doc);
  if (book >= 0) {
    for (size_t i = 0; i < entryCount_; i++) {
      Entry& entry = entries_[i];
      if (entry.day != day || entry.book != book) continue;
      entry.seconds = static_cast<uint16_t>(std::min<uint32_t>(UINT16_MAX - entry.seconds, seconds) + entry.seconds);
      return &entry;
    }
  }
  // A day already dropped stays out: added again it would show a part of its reading.
  if (cutDay_ != NO_DAY && day <= cutDay_) return nullptr;
  // Without a today a newer day moves the window.
  while (today_ == NO_DAY && entryCount_ > 0 && entries_[entryCount_ - 1].day <= day - WINDOW) entryCount_--;
  while (entryCount_ == MAX_ENTRIES || (book < 0 && freeBook() < 0)) {
    const int32_t oldest = entries_[entryCount_ - 1].day;
    cutDay_ = std::min(day, oldest);
    // One day alone fills a cap: keep what it has.
    if (day < oldest || (day == oldest && oldest == entries_[0].day)) return nullptr;
    while (entryCount_ > 0 && entries_[entryCount_ - 1].day == oldest) entryCount_--;
    if (day == oldest) return nullptr;
  }
  if (book < 0) {
    book = freeBook();
    if (book == bookCount_) bookCount_++;
    memcpy(books_[book].doc, doc, sizeof(doc));
    books_[book].title[0] = '\0';
  }
  size_t at = entryCount_++;
  for (; at > 0 && entries_[at - 1].day < day; at--) entries_[at] = entries_[at - 1];
  entries_[at] = Entry{static_cast<uint16_t>(day),
                       static_cast<uint16_t>(std::min<uint32_t>(seconds, UINT16_MAX)),
                       UNKNOWN_BP,
                       UNKNOWN_BP,
                       static_cast<uint8_t>(book),
                       false};
  return &entries_[at];
}

// Only the first finish counts, as on Finished Books. A session dated late can come after a newer one.
void TimelineStore::markFinished(Entry& entry) {
  for (size_t i = 0; i < entryCount_; i++) {
    Entry& other = entries_[i];
    if (other.book != entry.book || !other.finished) continue;
    if (other.day <= entry.day) return;
    other.finished = false;
  }
  entry.finished = true;
}

bool TimelineStore::inWindow(const int32_t day) const {
  if (day < 0) return false;
  if (today_ != NO_DAY) return day > today_ - WINDOW && day <= today_ + 1;
  return entryCount_ == 0 || day > entries_[0].day - WINDOW;
}

int32_t TimelineStore::cutDay() const {
  const int32_t day = std::max(cutDay_, sourceCutDay_);
  return inWindow(day) ? day : NO_DAY;
}

int TimelineStore::findBook(const uint8_t (&doc)[DOC_BYTES]) const {
  for (int i = 0; i < bookCount_; i++) {
    if (memcmp(books_[i].doc, doc, sizeof(doc)) == 0) return i;
  }
  return -1;
}

int TimelineStore::freeBook() const {
  if (bookCount_ < MAX_BOOKS) return bookCount_;
  for (int i = 0; i < bookCount_; i++) {
    const bool used =
        std::any_of(entries_, entries_ + entryCount_, [i](const Entry& entry) { return entry.book == i; });
    if (!used) return i;
  }
  return -1;
}

void TimelineStore::setTitle(Book& book, const char* title) {
  constexpr char ELLIPSIS[] = "\xE2\x80\xA6";
  const size_t length = strlen(title);
  if (length < TITLE_SIZE) {
    memcpy(book.title, title, length + 1);
    return;
  }
  const int kept = utf8SafeTruncateBuffer(title, static_cast<int>(TITLE_SIZE - sizeof(ELLIPSIS)));
  memcpy(book.title, title, kept);
  memcpy(book.title + kept, ELLIPSIS, sizeof(ELLIPSIS));
}

void TimelineStore::document(const Entry& entry, char (&out)[SessionLogReader::DOC_ID_LENGTH + 1]) const {
  constexpr char HEX_DIGITS[] = "0123456789abcdef";
  char* at = out;
  for (const uint8_t byte : books_[entry.book].doc) {
    *at++ = HEX_DIGITS[byte >> 4];
    *at++ = HEX_DIGITS[byte & 0xf];
  }
  *at = '\0';
}

#endif
