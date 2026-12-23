#if CROSSMX_READING_STATS

#include "PendingPosition.h"

#include <CredentialIntegrity.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <memory>
#include <string_view>
#include <type_traits>

namespace pendingPosition {

namespace {

constexpr uint8_t FLAG_REMOTE = 0x01;
constexpr uint8_t FLAG_MOVE = 0x02;
constexpr uint8_t FLAG_OFFSET = 0x04;
constexpr uint8_t FLAG_HINTS = 0x08;
constexpr uint8_t FLAG_PARAGRAPH = 0x10;
constexpr uint8_t ALL_FLAGS = FLAG_REMOTE | FLAG_MOVE | FLAG_OFFSET | FLAG_HINTS | FLAG_PARAGRAPH;

// The file as it is, see the offset table in the header.
struct FileRecord {
  uint8_t version;
  uint8_t flags;
  uint8_t pagesRead;
  uint8_t zero0;
  char book[DOC_LENGTH];
  char remoteDocument[DOC_LENGTH];
  float remotePercentage;
  int64_t remoteTimestamp;
  char remoteProgress[MAX_PROGRESS + 1];
  uint16_t hintSpine;
  uint16_t hintPage;
  uint16_t hintPageCount;
  uint16_t hintParagraph;
  uint16_t oldSpine;
  uint16_t oldPage;
  uint16_t oldPageCount;
  uint16_t zero1;
  uint32_t oldTextOffset;
  float oldPercentage;
  float newPercentage;
  uint32_t crc;
};
static_assert(sizeof(FileRecord) == FILE_SIZE);
static_assert(offsetof(FileRecord, crc) == FILE_SIZE - 4);
static_assert(std::is_trivially_copyable_v<FileRecord>);
static_assert(std::endian::native == std::endian::little);

enum class Loaded : uint8_t { EMPTY, READY, FAILED };

// Too large for the stack. Zeroed; null when out of memory.
std::unique_ptr<FileRecord> allocate() {
  auto record = makeUniqueNoThrow<FileRecord>();
  if (!record) LOG_ERR("PEND", "Out of memory");
  return record;
}

void clear(FileRecord& record) { std::memset(&record, 0, sizeof(record)); }

uint32_t checksum(const FileRecord& record) {
  return credential_integrity::crc32({reinterpret_cast<const char*>(&record), FILE_SIZE - sizeof(record.crc)});
}

bool usable(const FileRecord& record) {
  const uint8_t flags = record.flags;
  if (record.version != VERSION || record.crc != checksum(record)) return false;
  if (flags == 0 || (flags & ~ALL_FLAGS) != 0) return false;
  if ((flags & FLAG_OFFSET) && !(flags & FLAG_MOVE)) return false;
  if ((flags & FLAG_HINTS) && !(flags & FLAG_REMOTE)) return false;
  if ((flags & FLAG_PARAGRAPH) && !(flags & FLAG_HINTS)) return false;
  return std::memchr(record.remoteProgress, '\0', sizeof(record.remoteProgress)) != nullptr;
}

// The backup goes first: a power cut between the two must not bring the older copy back.
bool discard() {
  if (Storage.exists(BACKUP_PATH) && !Storage.remove(BACKUP_PATH)) return false;
  return !Storage.exists(PATH) || Storage.remove(PATH);
}

// EMPTY and FAILED leave the record zeroed. FAILED: a file is there that could not be read; it is kept.
Loaded load(FileRecord& record) {
  clear(record);
  // Alone, the backup is the state: a power cut fell inside Storage.replaceFile.
  const char* path = Storage.exists(PATH) ? PATH : (Storage.exists(BACKUP_PATH) ? BACKUP_PATH : nullptr);
  if (!path) return Loaded::EMPTY;
  HalFile file = Storage.open(path);
  if (!file) return Loaded::FAILED;
  const bool sizeOk = file.size() == FILE_SIZE;
  const bool read = sizeOk && file.read(&record, FILE_SIZE) == static_cast<int>(FILE_SIZE);
  file.close();
  if (sizeOk && !read) {
    clear(record);
    return Loaded::FAILED;
  }
  if (read && usable(record)) return Loaded::READY;
  LOG_ERR("PEND", "Unknown or damaged pending position removed");
  discard();
  clear(record);
  return Loaded::EMPTY;
}

bool writeFile(const FileRecord& record) {
  Storage.mkdir("/.crosspoint");
  // A cut inside an earlier replace left a .bak. Alone it is the state: take it back. Beside the file it is older,
  // and the next replace would restore it over the file.
  if (Storage.exists(BACKUP_PATH)) {
    const bool settled = Storage.exists(PATH) ? Storage.remove(BACKUP_PATH) : Storage.rename(BACKUP_PATH, PATH);
    if (!settled) return false;
  }
  HalFile file = Storage.open(TEMP_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool wrote = file.write(reinterpret_cast<const uint8_t*>(&record), FILE_SIZE) == FILE_SIZE;
  const bool closed = file.close();
  if (wrote && closed && Storage.replaceFile(TEMP_PATH, PATH)) return true;
  Storage.remove(TEMP_PATH);
  return false;
}

bool save(FileRecord& record) {
  bool saved;
  if ((record.flags & (FLAG_REMOTE | FLAG_MOVE)) == 0) {
    saved = discard();
  } else {
    record.version = VERSION;
    record.crc = checksum(record);
    saved = writeFile(record);
  }
  if (!saved) LOG_ERR("PEND", "Pending position not saved");
  return saved;
}

bool isBook(const FileRecord& record, const std::string& book) {
  return std::string_view(record.book, DOC_LENGTH) == book;
}

// The stored record when it holds that part for the book, else null.
std::unique_ptr<FileRecord> find(const std::string& book, const uint8_t part) {
  auto record = allocate();
  if (!record || load(*record) != Loaded::READY || !(record->flags & part) || !isBook(*record, book)) return nullptr;
  return record;
}

// The record to add to for the book: its stored one, else an empty one. Null when storage or memory failed.
std::unique_ptr<FileRecord> recordFor(const std::string& book) {
  auto record = allocate();
  if (!record) return nullptr;
  const Loaded loaded = load(*record);
  if (loaded == Loaded::FAILED) return nullptr;
  if (loaded == Loaded::EMPTY || !isBook(*record, book)) {
    clear(*record);
    std::memcpy(record->book, book.data(), DOC_LENGTH);
  }
  return record;
}

float fraction(const float percentage) { return std::isfinite(percentage) ? std::clamp(percentage, 0.0f, 1.0f) : 0.0f; }

void dropRemote(FileRecord& record) {
  record.flags &= static_cast<uint8_t>(~(FLAG_REMOTE | FLAG_HINTS | FLAG_PARAGRAPH));
  std::memset(record.remoteDocument, 0, sizeof(record.remoteDocument));
  std::memset(record.remoteProgress, 0, sizeof(record.remoteProgress));
  record.remotePercentage = 0;
  record.remoteTimestamp = 0;
  record.hintSpine = 0;
  record.hintPage = 0;
  record.hintPageCount = 0;
  record.hintParagraph = 0;
}

void readRemote(const FileRecord& record, RemotePosition& out) {
  out.document.assign(record.remoteDocument, DOC_LENGTH);
  out.progress = record.remoteProgress;
  out.percentage = record.remotePercentage;
  out.timestamp = record.remoteTimestamp;
  out.hints.reset();
  if (!(record.flags & FLAG_HINTS)) return;
  auto& hints = out.hints.emplace();
  hints.spineIndex = record.hintSpine;
  hints.pageNumber = record.hintPage;
  hints.totalPages = record.hintPageCount;
  if (record.flags & FLAG_PARAGRAPH) hints.paragraphIndex = record.hintParagraph;
}

void dropMove(FileRecord& record) {
  record.flags &= static_cast<uint8_t>(~(FLAG_MOVE | FLAG_OFFSET));
  record.pagesRead = 0;
  record.oldSpine = 0;
  record.oldPage = 0;
  record.oldPageCount = 0;
  record.oldTextOffset = 0;
  record.oldPercentage = 0;
  record.newPercentage = 0;
}

// Removes one part of the book's record. Success when there is nothing to remove.
bool drop(const std::string& book, const uint8_t part, void (*dropPart)(FileRecord&)) {
  auto record = allocate();
  if (!record) return false;
  const Loaded loaded = load(*record);
  if (loaded == Loaded::FAILED) return false;
  if (loaded == Loaded::EMPTY || !(record->flags & part) || !isBook(*record, book)) return true;
  dropPart(*record);
  return save(*record);
}

}  // namespace

bool keepRemote(const std::string& book, const RemotePosition& remote) {
  // An embedded NUL would cut the text on reading it back.
  if (book.size() != DOC_LENGTH || remote.document.size() != DOC_LENGTH || remote.progress.size() > MAX_PROGRESS ||
      remote.progress.find('\0') != std::string::npos) {
    return false;
  }
  auto record = recordFor(book);
  if (!record) return false;
  const float percentage = fraction(remote.percentage);
  if (record->flags & FLAG_REMOTE) {
    RemotePosition stored;
    readRemote(*record, stored);
    if (stored.document == remote.document && stored.progress == remote.progress && stored.percentage == percentage &&
        stored.timestamp == remote.timestamp && stored.hints == remote.hints) {
      return true;
    }
  }
  dropRemote(*record);
  record->flags |= FLAG_REMOTE;
  std::memcpy(record->remoteDocument, remote.document.data(), DOC_LENGTH);
  std::memcpy(record->remoteProgress, remote.progress.data(), remote.progress.size());
  record->remotePercentage = percentage;
  record->remoteTimestamp = remote.timestamp;
  if (remote.hints) {
    record->flags |= FLAG_HINTS;
    record->hintSpine = remote.hints->spineIndex;
    record->hintPage = remote.hints->pageNumber;
    record->hintPageCount = remote.hints->totalPages;
    if (remote.hints->paragraphIndex) {
      record->flags |= FLAG_PARAGRAPH;
      record->hintParagraph = *remote.hints->paragraphIndex;
    }
  }
  return save(*record);
}

bool loadRemote(const std::string& book, RemotePosition& out) {
  const auto record = find(book, FLAG_REMOTE);
  if (!record) return false;
  readRemote(*record, out);
  return true;
}

bool clearRemote(const std::string& book) { return drop(book, FLAG_REMOTE, dropRemote); }

bool recordMove(const std::string& book, const Move& move) {
  if (book.size() != DOC_LENGTH) return false;
  auto record = recordFor(book);
  if (!record) return false;
  dropRemote(*record);
  dropMove(*record);
  record->flags |= move.visibleTextOffset ? FLAG_MOVE | FLAG_OFFSET : FLAG_MOVE;
  record->oldSpine = move.spineIndex;
  record->oldPage = move.pageNumber;
  record->oldPageCount = move.pageCount;
  record->oldTextOffset = move.visibleTextOffset.value_or(0);
  record->oldPercentage = fraction(move.oldPercentage);
  record->newPercentage = fraction(move.newPercentage);
  return save(*record);
}

bool loadMove(const std::string& book, Move& out) {
  const auto record = find(book, FLAG_MOVE);
  if (!record) return false;
  out.spineIndex = record->oldSpine;
  out.pageNumber = record->oldPage;
  out.pageCount = record->oldPageCount;
  out.visibleTextOffset.reset();
  if (record->flags & FLAG_OFFSET) out.visibleTextOffset = record->oldTextOffset;
  out.oldPercentage = record->oldPercentage;
  out.newPercentage = record->newPercentage;
  return true;
}

bool moveUsed(const std::string& book) { return drop(book, FLAG_MOVE, dropMove); }

bool endOtherMove(const std::string& book) {
  auto record = allocate();
  if (!record) return false;
  const Loaded loaded = load(*record);
  if (loaded == Loaded::FAILED) return false;
  if (loaded == Loaded::EMPTY || !(record->flags & FLAG_MOVE) || isBook(*record, book)) return true;
  dropMove(*record);
  return save(*record);
}

bool pageRead(const std::string& book) {
  auto record = allocate();
  if (!record) return true;
  const Loaded loaded = load(*record);
  if (loaded == Loaded::FAILED) return true;
  if (loaded == Loaded::EMPTY || !(record->flags & FLAG_MOVE) || !isBook(*record, book)) return false;
  if (record->pagesRead + 1 < GO_BACK_PAGES) {
    ++record->pagesRead;
    save(*record);
    return true;
  }
  dropMove(*record);
  return !save(*record);
}

bool bookLeft(const std::string& book, const Leave leave) { return leave == Leave::SLEEP || moveUsed(book); }

}  // namespace pendingPosition

#endif
