#if CROSSMX_READING_STATS

#include "SeenRecords.h"

#include <HalStorage.h>
#include <KOReaderXPath.h>
#include <Logging.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace seenRecords {

namespace {
constexpr size_t DOC_BYTES = 16;
// A server may round the percentage: 0.01 percentage points.
constexpr uint32_t PERCENTAGE_TOLERANCE = 100;

template <typename T>
void putLe(uint8_t* out, T value) {
  for (size_t i = 0; i < sizeof(T); i++) out[i] = static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * i));
}

template <typename T>
T getLe(const uint8_t* in) {
  uint64_t value = 0;
  for (size_t i = 0; i < sizeof(T); i++) value |= static_cast<uint64_t>(in[i]) << (8 * i);
  return static_cast<T>(value);
}

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool docFromHex(const std::string& hex, uint8_t out[DOC_BYTES]) {
  if (hex.size() != 2 * DOC_BYTES) return false;
  for (size_t i = 0; i < DOC_BYTES; i++) {
    const int high = hexValue(hex[2 * i]);
    const int low = hexValue(hex[2 * i + 1]);
    if (high < 0 || low < 0) return false;
    out[i] = static_cast<uint8_t>((high << 4) | low);
  }
  return true;
}

void encode(uint8_t out[RECORD_SIZE], const uint8_t doc[DOC_BYTES], const Record& record) {
  std::memcpy(out, doc, DOC_BYTES);
  putLe(out + 16, record.timestamp);
  putLe(out + 24, record.position);
  putLe(out + 28, record.percentage);
}

Record decode(const uint8_t in[RECORD_SIZE]) {
  return {getLe<int64_t>(in + 16), getLe<uint32_t>(in + 24), getLe<uint32_t>(in + 28)};
}

const char* storedPath() {
  if (Storage.exists(PATH)) return PATH;
  return Storage.exists(BACKUP_PATH) ? BACKUP_PATH : nullptr;
}

enum class Opened : uint8_t { EMPTY, READY, FAILED };

// READY leaves the file at its first record. EMPTY: no file, or one this version does not know.
Opened openRecords(HalFile& file, uint32_t& count) {
  count = 0;
  const char* path = storedPath();
  if (!path) return Opened::EMPTY;
  file = Storage.open(path);
  if (!file) return Opened::FAILED;
  uint8_t header[HEADER_SIZE];
  if (file.read(header, HEADER_SIZE) == static_cast<int>(HEADER_SIZE) && header[0] == VERSION) {
    count = getLe<uint32_t>(header + 4);
    if (count <= MAX_BOOKS && file.size() == HEADER_SIZE + size_t{count} * RECORD_SIZE) return Opened::READY;
  }
  LOG_ERR("SEEN", "Seen records not usable, starting over");
  file.close();
  count = 0;
  return Opened::EMPTY;
}

bool readRecord(HalFile& file, uint8_t out[RECORD_SIZE]) {
  return file.read(out, RECORD_SIZE) == static_cast<int>(RECORD_SIZE);
}

bool copyRecords(HalFile& in, HalFile& out, const uint32_t count, const uint32_t dropFirst,
                 const uint8_t doc[DOC_BYTES]) {
  uint8_t raw[RECORD_SIZE];
  for (uint32_t i = 0; i < count; i++) {
    if (!readRecord(in, raw)) return false;
    if (i < dropFirst || std::memcmp(raw, doc, DOC_BYTES) == 0) continue;
    if (out.write(raw, RECORD_SIZE) != RECORD_SIZE) return false;
  }
  return true;
}
}  // namespace

Record make(const std::string& position, const float percentage, const int64_t timestamp) {
  // The download normalizes the XPath; an uploaded one must give the same hash.
  std::string text = position;
  normalizeEpubBodies(text);
  Record record;
  record.timestamp = timestamp;
  record.position = 2166136261u;
  for (const char c : text) record.position = (record.position ^ static_cast<uint8_t>(c)) * 16777619u;
  const float clamped = std::isfinite(percentage) ? std::clamp(percentage, 0.0f, 1.0f) : 0.0f;
  record.percentage = static_cast<uint32_t>(clamped * 1000000.0f + 0.5f);
  return record;
}

bool same(const Record& a, const Record& b) {
  if (a.timestamp != 0 && b.timestamp != 0 && a.timestamp != b.timestamp) return false;
  const uint32_t apart = a.percentage > b.percentage ? a.percentage - b.percentage : b.percentage - a.percentage;
  return a.position == b.position && apart <= PERCENTAGE_TOLERANCE;
}

std::optional<Record> handled(const std::string& documentHash) {
  uint8_t doc[DOC_BYTES];
  if (!docFromHex(documentHash, doc)) return std::nullopt;
  HalFile file;
  uint32_t count = 0;
  if (openRecords(file, count) != Opened::READY) return std::nullopt;
  uint8_t raw[RECORD_SIZE];
  std::optional<Record> result;
  for (uint32_t i = 0; i < count && readRecord(file, raw); i++) {
    if (std::memcmp(raw, doc, DOC_BYTES) != 0) continue;
    result = decode(raw);
    break;
  }
  file.close();
  return result;
}

Match match(const std::string& documentHash, const Record& record) {
  const auto known = handled(documentHash);
  if (!known) return Match::NONE;
  return same(*known, record) ? Match::SAME : Match::DIFFERENT;
}

bool remember(const std::string& documentHash, const Record& record) {
  uint8_t doc[DOC_BYTES];
  if (!docFromHex(documentHash, doc)) return false;

  HalFile in;
  uint32_t count = 0;
  const Opened opened = openRecords(in, count);
  if (opened == Opened::FAILED) return false;  // the records of the other books must not be lost

  uint8_t raw[RECORD_SIZE];
  bool known = false;
  for (uint32_t i = 0; i < count && !known; i++) {
    if (!readRecord(in, raw)) {
      in.close();
      return false;
    }
    known = std::memcmp(raw, doc, DOC_BYTES) == 0;
  }
  uint8_t added[RECORD_SIZE];
  encode(added, doc, record);
  if (known && std::memcmp(raw, added, RECORD_SIZE) == 0) {
    in.close();
    return true;
  }

  const uint32_t dropFirst = !known && count >= MAX_BOOKS ? 1 : 0;
  uint8_t header[HEADER_SIZE] = {VERSION};
  putLe<uint32_t>(header + 4, count - dropFirst + (known ? 0 : 1));

  Storage.mkdir("/.crosspoint");
  HalFile out = Storage.open(TEMP_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  bool ok = static_cast<bool>(out);
  ok = ok && out.write(header, HEADER_SIZE) == HEADER_SIZE;
  if (opened == Opened::READY) {
    ok = ok && in.seek(HEADER_SIZE) && copyRecords(in, out, count, dropFirst, doc);
    in.close();
  }
  ok = ok && out.write(added, RECORD_SIZE) == RECORD_SIZE;
  if (out) ok = out.close() && ok;
  if (ok && Storage.replaceFile(TEMP_PATH, PATH)) return true;
  Storage.remove(TEMP_PATH);
  LOG_ERR("SEEN", "Could not store the handled record");
  return false;
}

}  // namespace seenRecords

#endif
