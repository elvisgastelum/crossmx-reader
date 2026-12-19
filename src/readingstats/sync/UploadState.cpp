#if CROSSMX_READING_STATS

#include "UploadState.h"

#include <Logging.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>

namespace {
void putU32(uint8_t* p, const uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t getU32(const uint8_t* p) {
  return uint32_t{p[0]} | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24;
}

// FNV-1a, 32 bit.
uint32_t hashAccount(const std::string& account) {
  uint32_t hash = 2166136261u;
  for (const char c : account) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
  return hash;
}

// HalFile::close() asserts on a file that was never opened.
void closeIfOpen(HalFile& file) {
  if (file) file.close();
}

bool writeAll(HalFile& file, const void* data, const size_t size) { return file.write(data, size) == size; }

const UploadState::BookAck* findAck(const UploadState::BookAck* acks, const size_t count, const uint32_t index) {
  for (size_t i = 0; i < count; i++) {
    if (acks[i].index == index) return &acks[i];
  }
  return nullptr;
}
}  // namespace

UploadState::Load UploadState::load(const std::string& account) {
  closeIfOpen(records_);
  ready_ = false;
  account_ = account;
  globalAck_ = NOT_SENT;
  bookCount_ = 0;
  recordsAt_ = 0;
  // Storage.replaceFile moves the old file to .bak before the new one takes its place; after a
  // power loss between the two the .bak is the state. The next replaceFile restores it first.
  source_ = Storage.exists(PATH) ? PATH : (Storage.exists(BACKUP_PATH) ? BACKUP_PATH : nullptr);
  if (!source_) return Load::NONE;
  HalFile file = Storage.open(source_);
  uint8_t header[HEADER_SIZE] = {};
  const int read = file ? file.read(header, HEADER_SIZE) : -1;
  if (read < static_cast<int>(COUNTER_ID_END)) {
    closeIfOpen(file);
    LOG_ERR("RSU", "Upload state unreadable: stats upload stays off");
    return Load::UNREADABLE;
  }
  // Every version keeps the counter id at bytes 4..19, so another version keeps it too.
  std::memcpy(counterId_, header + 4, COUNTER_ID_BYTES);
  ready_ = true;
  // Acknowledgements count only for this version, the same account and an intact file.
  const uint32_t count = getU32(header + 24);
  const size_t length = header[28] | (static_cast<size_t>(header[29]) << 8);
  char stored[MAX_ACCOUNT];
  if (read == static_cast<int>(HEADER_SIZE) && header[0] == VERSION && length == account.size() &&
      length <= MAX_ACCOUNT && file.size() == HEADER_SIZE + length + size_t{count} * RECORD_SIZE &&
      file.read(stored, length) == static_cast<int>(length) && account.compare(0, length, stored, length) == 0) {
    globalAck_ = getU32(header + 20);
    bookCount_ = count;
    recordsAt_ = static_cast<uint32_t>(HEADER_SIZE + length);
  }
  closeIfOpen(file);
  return Load::READY;
}

bool UploadState::create(const std::string& account) {
  closeIfOpen(records_);
  account_ = account;
  esp_fill_random(counterId_, COUNTER_ID_BYTES);
  globalAck_ = NOT_SENT;
  bookCount_ = 0;
  ready_ = write(NOT_SENT, nullptr, 0);
  return ready_;
}

void UploadState::counterIdHex(char out[COUNTER_ID_HEX + 1]) const {
  for (size_t i = 0; i < COUNTER_ID_BYTES; i++) snprintf(out + 2 * i, 3, "%02x", counterId_[i]);
}

uint32_t UploadState::bookAck(const size_t index, const uint8_t doc[DOC_BYTES]) {
  if (!ready_ || index >= bookCount_) return NOT_SENT;
  if (!records_) {
    records_ = Storage.open(source_);
    if (!records_) return NOT_SENT;
  }
  uint8_t record[RECORD_SIZE];
  if (!records_.seek(recordsAt_ + index * RECORD_SIZE) ||
      records_.read(record, RECORD_SIZE) != static_cast<int>(RECORD_SIZE) || std::memcmp(record, doc, DOC_BYTES) != 0) {
    return NOT_SENT;
  }
  return getU32(record + DOC_BYTES);
}

bool UploadState::save(const uint32_t globalAck, const BookAck* acks, const size_t count) {
  if (!ready_) return false;
  closeIfOpen(records_);
  return write(globalAck, acks, count);
}

bool UploadState::write(const uint32_t globalAck, const BookAck* acks, const size_t count) {
  // An overlong account cannot be stored, so nothing is sent for it: an id that is not kept must never go out.
  if (account_.size() > MAX_ACCOUNT) return false;
  uint32_t newCount = bookCount_;
  for (size_t i = 0; i < count; i++) {
    if (acks[i].index >= newCount) newCount = acks[i].index + 1;
  }

  Storage.mkdir("/.crosspoint");
  HalFile out = Storage.open(TEMP_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!out) return false;
  HalFile in;
  if (bookCount_ > 0) {
    in = Storage.open(source_);
    if (!in || !in.seek(recordsAt_)) {
      closeIfOpen(in);
      out.close();
      Storage.remove(TEMP_PATH);
      return false;
    }
  }

  uint8_t header[HEADER_SIZE] = {};
  header[0] = VERSION;
  std::memcpy(header + 4, counterId_, COUNTER_ID_BYTES);
  putU32(header + 20, globalAck);
  putU32(header + 24, newCount);
  header[28] = static_cast<uint8_t>(account_.size() & 0xff);
  header[29] = static_cast<uint8_t>(account_.size() >> 8);
  bool ok = writeAll(out, header, HEADER_SIZE) && writeAll(out, account_.data(), account_.size());
  uint8_t record[RECORD_SIZE];
  for (uint32_t i = 0; ok && i < newCount; i++) {
    std::memset(record, 0, RECORD_SIZE);
    if (i < bookCount_ && in.read(record, RECORD_SIZE) != static_cast<int>(RECORD_SIZE)) ok = false;
    if (const BookAck* ack = findAck(acks, count, i)) {
      std::memcpy(record, ack->doc, DOC_BYTES);
      putU32(record + DOC_BYTES, ack->fingerprint);
    }
    ok = ok && writeAll(out, record, RECORD_SIZE);
  }
  closeIfOpen(in);
  ok = out.close() && ok;
  if (!ok || !Storage.replaceFile(TEMP_PATH, PATH)) {
    Storage.remove(TEMP_PATH);
    LOG_ERR("RSU", "Could not write the upload state");
    return false;
  }
  source_ = PATH;
  globalAck_ = globalAck;
  bookCount_ = newCount;
  recordsAt_ = static_cast<uint32_t>(HEADER_SIZE + account_.size());
  return true;
}

bool UploadState::recordResult(const Result result, const uint32_t at, const std::string& account) {
  uint8_t record[RESULT_SIZE] = {};
  record[0] = RESULT_VERSION;
  record[1] = static_cast<uint8_t>(result);
  putU32(record + 4, at);
  putU32(record + 8, hashAccount(account));
  Storage.mkdir("/.crosspoint");
  HalFile out = Storage.open(RESULT_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!out) {
    LOG_ERR("RSU", "Could not write the upload result");
    return false;
  }
  const bool ok = writeAll(out, record, RESULT_SIZE);
  if (!out.close() || !ok) {
    LOG_ERR("RSU", "Could not write the upload result");
    return false;
  }
  return true;
}

UploadState::LastUpload UploadState::lastUpload(const std::string& account) {
  HalFile file = Storage.open(RESULT_PATH);
  if (!file) return {};
  uint8_t record[RESULT_SIZE] = {};
  const int read = file.read(record, RESULT_SIZE);
  closeIfOpen(file);
  if (read != static_cast<int>(RESULT_SIZE) || record[0] != RESULT_VERSION ||
      getU32(record + 8) != hashAccount(account)) {
    return {};
  }
  if (record[1] != static_cast<uint8_t>(Result::UPLOADED) && record[1] != static_cast<uint8_t>(Result::FAILED)) {
    return {};
  }
  return {static_cast<Result>(record[1]), getU32(record + 4)};
}

#endif
