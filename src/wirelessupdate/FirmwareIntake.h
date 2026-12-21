#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "Protocol.h"
#include "network/FirmwareBoardTag.h"

// Receives one uploaded firmware image and decides whether it may be kept. It never installs anything.
namespace wirelessupdate {

// Fixed names inside protectedpaths::FW_STAGE_DIR, so no code has to search the directory.
inline constexpr const char* STAGED_FIRMWARE_PATH = "/.crosspoint/fwstage/firmware.bin";
inline constexpr const char* PARTIAL_FIRMWARE_PATH = "/.crosspoint/fwstage/firmware.bin.part";

// Same value as FIRMWARE_SIZE_CAP in scripts/firmware_size_guard.py, which caps the release builds.
// A larger dev build is refused too.
inline constexpr uint32_t MAX_FIRMWARE_SIZE = 6291456;

// Free space that must remain after the image, for FAT overhead and the files the reader itself saves.
inline constexpr uint32_t FREE_SPACE_MARGIN = 1024 * 1024;

// The largest image begin() accepts for an app slot of `slotSize` bytes.
constexpr uint32_t maxImageSize(const uint32_t slotSize) {
  return slotSize < MAX_FIRMWARE_SIZE ? slotSize : MAX_FIRMWARE_SIZE;
}

// Where the image goes. Only a successful finish() puts a file at STAGED_FIRMWARE_PATH.
class FirmwareSink {
 public:
  virtual ~FirmwareSink() = default;
  // Creates an empty PARTIAL_FIRMWARE_PATH, replacing one that a power loss left behind.
  virtual bool open() = 0;
  // False unless all `len` bytes were stored.
  virtual bool write(const uint8_t* data, size_t len) = 0;
  // Flushes and closes the partial file, then renames it to STAGED_FIRMWARE_PATH, replacing an older one.
  virtual bool commit() = 0;
  // Closes and removes the partial file. Also called after a failed open(), write() or commit().
  virtual void discard() = 0;
};

// Streaming SHA-256 backend. False means the hash failed.
class Sha256Stream {
 public:
  virtual ~Sha256Stream() = default;
  // Starts a new hash, dropping an unfinished one.
  virtual bool start() = 0;
  virtual bool update(const uint8_t* data, size_t len) = 0;
  virtual bool finish(uint8_t (&out)[HASH_SIZE]) = 0;
};

// What the client declared about the image. begin() copies what it needs.
struct ImageClaim {
  uint64_t size;
  std::string_view board;
  const uint8_t* sha256;  // HASH_SIZE bytes, or nullptr when the client sent none
};

// What the device can take, read just before begin().
struct IntakeTarget {
  uint32_t slotSize;
  bool sdPresent;
  uint64_t sdFree;
};

// Every call returns the error to answer with, or nullopt on success. A failure discards the partial file and
// ends the upload; later write() and finish() calls repeat its error, so the rest of a refused body can be drained.
// Not thread-safe: use it from one task.
class FirmwareIntake {
 public:
  // Both are borrowed and must outlive the intake.
  FirmwareIntake(FirmwareSink& sink, Sha256Stream& sha256) : sink(sink), sha256(sha256) {}
  ~FirmwareIntake() { abort(); }
  FirmwareIntake(const FirmwareIntake&) = delete;
  FirmwareIntake& operator=(const FirmwareIntake&) = delete;

  // Refuses before the sink is touched. Busy leaves the running upload alone: a caller that got it must not call
  // write() or finish(), which would act on that upload.
  std::optional<Error> begin(const ImageClaim& claim, const IntakeTarget& target);
  std::optional<Error> write(const uint8_t* data, size_t len);
  // On success the checked image is at STAGED_FIRMWARE_PATH and `computed` holds its SHA-256.
  std::optional<Error> finish(uint8_t (&computed)[HASH_SIZE]);
  // For a disconnect or a cancel. Does nothing when no upload is running.
  void abort();

 private:
  Error fail(Error error);

  FirmwareSink& sink;
  Sha256Stream& sha256;
  board_tag::Scanner tagScanner;
  uint8_t declaredSha256[HASH_SIZE] = {};
  uint32_t declaredSize = 0;
  uint32_t received = 0;
  bool hashDeclared = false;
  bool receiving = false;
  Error lastError = Error::UploadAborted;
};

}  // namespace wirelessupdate
