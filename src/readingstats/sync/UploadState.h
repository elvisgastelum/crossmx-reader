#pragma once

#if CROSSMX_READING_STATS

#include <HalStorage.h>

#include <cstddef>
#include <cstdint>
#include <string>

// What the stats upload last had acknowledged, and the counter id it sends.
//
// File /.crosspoint/reading_stats_upload.bin, written as reading_stats_upload.tmp
// and then moved over the old file (Storage.replaceFile). Layout, little-endian:
//   Header, HEADER_SIZE (32) bytes:
//     0 u8 VERSION, 1..3 zero
//     4 counter id[16] (binary; sent as 32 lowercase hex digits)
//    20 u32 fingerprint of the last acknowledged global snapshot, NOT_SENT when none
//    24 u32 book record count
//    28 u16 account length, 30..31 zero
//   Account bytes (SyncRequest::account()), at most MAX_ACCOUNT.
//   Book records, count x RECORD_SIZE (20) bytes, one per StatsCache book index:
//     0 doc[16] (binary)   16 u32 fingerprint of the last acknowledged item, NOT_SENT when none
//
// The counter id is made once, from the hardware random generator, and kept for
// good: crosspoint-sync counts a new id as a new set of counters, so a second id
// would add this device's whole history again. The acknowledgements belong to
// the stored account; another account keeps the id but starts with none.
//
// Version rule: bytes 4..19 hold the counter id in every version, so every
// version keeps it. A file with another version byte keeps the id and starts
// with no acknowledgements (everything is sent again, which the server takes
// as the same counters). Only a file too short to hold the id is UNREADABLE;
// then the upload sends nothing rather than make a second id. Deleting the file
// makes the server count this device's history twice. When Storage.replaceFile
// was cut off by a power loss, the state is read from PATH.bak.
// Bump VERSION whenever the layout after byte 19 changes.
//
// The outcome of this device's last upload attempt is kept apart, in
// /.crosspoint/reading_stats_upload_result.bin, so the file above keeps its format.
// Written in place (no temporary file): a torn file reads as NONE. Like the file above,
// it belongs to the sync account: another account reads as NONE. Layout, little-endian,
// RESULT_SIZE (12) bytes:
//   0 u8 RESULT_VERSION, 1 u8 result (Result), 2..3 zero
//   4 u32 Unix time of the attempt, 0 when the clock was not set
//   8 u32 FNV-1a 32-bit hash of the account string
class UploadState {
 public:
  static constexpr char PATH[] = "/.crosspoint/reading_stats_upload.bin";
  static constexpr char TEMP_PATH[] = "/.crosspoint/reading_stats_upload.tmp";
  // Storage.replaceFile's copy of the previous file while it swaps in the new one.
  static constexpr char BACKUP_PATH[] = "/.crosspoint/reading_stats_upload.bin.bak";
  static constexpr uint8_t VERSION = 1;
  static constexpr size_t HEADER_SIZE = 32;
  static constexpr size_t RECORD_SIZE = 20;
  static constexpr size_t COUNTER_ID_BYTES = 16;
  static constexpr size_t COUNTER_ID_HEX = 2 * COUNTER_ID_BYTES;
  static constexpr size_t COUNTER_ID_END = 4 + COUNTER_ID_BYTES;
  static constexpr size_t DOC_BYTES = 16;
  static constexpr size_t MAX_ACCOUNT = 512;
  static constexpr uint32_t NOT_SENT = 0;

  static constexpr char RESULT_PATH[] = "/.crosspoint/reading_stats_upload_result.bin";
  static constexpr uint8_t RESULT_VERSION = 1;
  static constexpr size_t RESULT_SIZE = 12;

  enum class Result : uint8_t { NONE, UPLOADED, FAILED };
  struct LastUpload {
    Result result = Result::NONE;
    uint32_t at = 0;  // Unix time of the attempt; 0 when the clock was not set
  };

  // Stores the outcome of an upload attempt for the account. False when the file cannot be written.
  static bool recordResult(Result result, uint32_t at, const std::string& account);
  // The stored outcome; NONE when the file is missing, short, of another version or of another account.
  static LastUpload lastUpload(const std::string& account);

  enum class Load : uint8_t {
    NONE,       // no file: no counter id yet
    READY,      // counter id known
    UNREADABLE  // too short to hold the counter id: send nothing
  };

  struct BookAck {
    uint32_t index;  // StatsCache book index
    uint8_t doc[DOC_BYTES];
    uint32_t fingerprint;
  };

  UploadState() = default;
  ~UploadState() {
    if (records_) records_.close();
  }
  UploadState(const UploadState&) = delete;
  UploadState& operator=(const UploadState&) = delete;

  Load load(const std::string& account);
  // After NONE: makes the counter id and writes the file with no acknowledgements.
  // False when the file cannot be written; then nothing may be sent.
  bool create(const std::string& account);

  // 32 lowercase hex digits and a NUL.
  void counterIdHex(char out[COUNTER_ID_HEX + 1]) const;
  uint32_t globalAck() const { return globalAck_; }
  // Acknowledged fingerprint of the book at a StatsCache index; NOT_SENT when the
  // record is missing or holds another doc.
  uint32_t bookAck(size_t index, const uint8_t doc[DOC_BYTES]);
  // Rewrites the file with globalAck and the given book records replaced; other
  // records are kept. False leaves the previous file.
  bool save(uint32_t globalAck, const BookAck* acks, size_t count);

 private:
  bool write(uint32_t globalAck, const BookAck* acks, size_t count);

  HalFile records_;            // open while bookAck() reads
  const char* source_ = PATH;  // PATH, or BACKUP_PATH after a cut-off replaceFile
  std::string account_;
  uint8_t counterId_[COUNTER_ID_BYTES] = {};
  uint32_t globalAck_ = NOT_SENT;
  uint32_t bookCount_ = 0;  // records in the file for account_
  uint32_t recordsAt_ = 0;  // file offset of record 0
  bool ready_ = false;
};

#endif
