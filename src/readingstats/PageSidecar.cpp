#if CROSSMX_READING_STATS

#include "PageSidecar.h"

#include <HalStorage.h>
#include <Logging.h>

namespace PageSidecar {
namespace {

bool validStart(const int64_t sessionStart) { return sessionStart > 0 && sessionStart <= int64_t{UINT32_MAX}; }

uint32_t readU32(const uint8_t* in) {
  return uint32_t{in[0]} | uint32_t{in[1]} << 8 | uint32_t{in[2]} << 16 | uint32_t{in[3]} << 24;
}

}  // namespace

bool append(const int64_t sessionStart, const uint16_t forwardPages) {
  if (!validStart(sessionStart)) return false;
  const auto start = static_cast<uint32_t>(sessionStart);
  const uint8_t record[RECORD_SIZE] = {
      static_cast<uint8_t>(start),        static_cast<uint8_t>(start >> 8),        static_cast<uint8_t>(start >> 16),
      static_cast<uint8_t>(start >> 24),  static_cast<uint8_t>(forwardPages),      static_cast<uint8_t>(forwardPages >> 8),
  };

  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_RDWR | O_CREAT);
  if (!file) {
    LOG_ERR("RSP", "Failed to open the page sidecar");
    return false;
  }
  size_t size = file.size();
  uint8_t version = 0;
  if (size > 0 && (!file.seek(0) || file.read(&version, 1) != 1)) {
    // A read error is not an unknown version: keep the saved records.
    file.close();
    LOG_ERR("RSP", "Failed to read the page sidecar version");
    return false;
  }
  bool ok = true;
  if (version != VERSION) {
    // Empty, or a layout this build cannot read: start the file over.
    const uint8_t header = VERSION;
    ok = file.truncate(0) && file.seek(0) && file.write(&header, 1) == 1;
    size = 1;
  } else {
    // A power cut can leave a partial record, which would shift every later one.
    const size_t whole = 1 + (size - 1) / RECORD_SIZE * RECORD_SIZE;
    if (whole != size) ok = file.truncate(whole);
    size = whole;
  }
  ok = ok && file.seek(size) && file.write(record, RECORD_SIZE) == RECORD_SIZE;
  ok = file.close() && ok;
  if (!ok) LOG_ERR("RSP", "Failed to write the page sidecar");
  return ok;
}

bool find(const int64_t sessionStart, uint16_t& forwardPages) {
  if (!validStart(sessionStart) || !Storage.exists(PATH)) return false;
  HalFile file = Storage.open(PATH);
  if (!file) return false;
  uint8_t version = 0;
  if (file.read(&version, 1) != 1 || version != VERSION) {
    file.close();
    return false;
  }
  const auto start = static_cast<uint32_t>(sessionStart);
  // Full reads are whole records; a partial record at the end is ignored.
  uint8_t chunk[RECORD_SIZE * 16];
  bool found = false;
  while (true) {
    const int count = file.read(chunk, sizeof(chunk));
    if (count <= 0) break;
    const size_t records = static_cast<size_t>(count) / RECORD_SIZE;
    for (size_t i = 0; i < records; ++i) {
      const uint8_t* record = chunk + i * RECORD_SIZE;
      if (readU32(record) != start) continue;
      forwardPages = static_cast<uint16_t>(record[4] | record[5] << 8);
      found = true;
    }
    if (static_cast<size_t>(count) < sizeof(chunk)) break;
  }
  file.close();
  return found;
}

}  // namespace PageSidecar

#endif
