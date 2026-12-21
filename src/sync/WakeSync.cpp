#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4  // crossmx: reading-stats

#include "WakeSync.h"

#include <Arduino.h>
#include <CrossPointPosition.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <ProgressMapper.h>
#include <SyncDeadline.h>
#include <WiFi.h>

#include <memory>
#include <optional>

#include "SyncEngine.h"
#include "activities/RenderLock.h"

namespace wakeSync {

namespace {
// The position saved by the reader, as the upload of Sync On Sleep would send it. Nothing when the book has no valid
// saved position. Frees the book before it returns: the request needs the memory.
std::optional<KOReaderProgress> localProgress(const std::string& bookPath) {
  auto epub = std::make_shared<Epub>(bookPath, "/.crosspoint");
  epub->setupCacheDir();
  if (!epub->load(false, true)) {
    LOG_ERR("SYNC", "Wake sync: could not load the book");
    return std::nullopt;
  }

  // Layout: EpubReaderUtils::saveProgress.
  uint8_t data[10];
  HalFile file;
  if (!Storage.openFileForRead("SYNC", epub->getCachePath() + "/progress.bin", file)) return std::nullopt;
  const size_t size = file.size();
  if ((size != 4 && size != 6 && size != 10) || file.read(data, size) != static_cast<int>(size)) return std::nullopt;
  file.close();

  CrossPointPosition position{data[0] + (data[1] << 8), data[2] + (data[3] << 8),
                              size >= 6 ? data[4] + (data[5] << 8) : 0};
  if (position.pageNumber == UINT16_MAX) position.pageNumber = 0;  // the stale last-page sentinel
  if (size == 10) {
    position.visibleTextOffset = static_cast<uint32_t>(data[6]) | (static_cast<uint32_t>(data[7]) << 8) |
                                 (static_cast<uint32_t>(data[8]) << 16) | (static_cast<uint32_t>(data[9]) << 24);
    position.hasVisibleTextOffset = true;
  }
  position.hasResolvedSpineIndex = true;
  position.hasMappedPage = true;

  // A saved index past the last chapter is the finished book, as the reader hands it over for Sync On Sleep.
  const int spineCount = epub->getSpineItemsCount();
  if (spineCount <= 0) return std::nullopt;
  if (position.spineIndex >= spineCount) {
    position = {spineCount - 1, 1, 2};
    position.hasResolvedSpineIndex = true;
  }
  return syncEngine::localProgress("", bookPath, epub.get(), position, ProgressMapper::toSavedProgress(epub, position));
}

// Checked before each phase, never during one: a live TLS connection would make the heap check fail for no reason.
struct Gate {
  const Options& options;

  bool pass(Result& why) const {
    if (options.stop && options.stop(options.context)) {
      why = Result::STOPPED;
    } else if (static_cast<uint32_t>(millis()) - options.startedAt >= options.limitMs) {
      why = Result::TIME_LIMIT;
    } else {
      const auto heap = HalMemory::getDefaultHeap();
      if (heap.freeBytes >= MIN_FREE && heap.largestBlockBytes >= MIN_BLOCK) return true;
      why = Result::LOW_MEMORY;
    }
    LOG_INF("SYNC", "Wake sync ended before a phase: result=%d", static_cast<int>(why));
    return false;
  }
};

void notify(const Options& options, const Phase phase) {
  if (options.onPhase) options.onPhase(options.context, phase);
}
}  // namespace

bool wanted(const std::string& bookPath) {
  return KOREADER_STORE.hasCredentials() && FsHelpers::hasEpubExtension(bookPath);
}

// Runs on the loop task only: SyncDeadline is not thread-safe. Progress goes first, unlike pull() which syncs the
// extensions first: with a short limit the position matters most.
Result run(const Options& options) {
  const uint32_t spent = static_cast<uint32_t>(millis()) - options.startedAt;
  if (spent >= options.limitMs) return Result::TIME_LIMIT;
  SyncDeadline deadline(millis, options.limitMs - spent);
  // Modem sleep can stall requests for seconds; the radio is turned off right after this work.
  WiFi.setSleep(false);

  const std::string documentHash = syncEngine::documentId(options.bookPath);
  if (documentHash.empty()) {
    LOG_ERR("SYNC", "Wake sync: no document id");
    return Result::NO_DOCUMENT;
  }

  const Gate gate{options};
  Result why = Result::DONE;
  if (!gate.pass(why)) return why;

  notify(options, Phase::PROGRESS);
  std::optional<KOReaderProgress> progress;
  {
    // The X4 is a C3: the chapter mapper and SyncRequest borrow the framebuffer.
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(options.renderer);
    progress = localProgress(options.bookPath);
    if (!progress) {
      LOG_INF("SYNC", "Wake sync: no saved position to upload");
    } else {
      // The book is freed now: check the memory for the request.
      if (!gate.pass(why)) return why;
      KOReaderProgress remote;
      const KOReaderSyncClient::Error result = KOReaderSyncClient::getProgress(documentHash, remote);
      // A failed request only skips the upload; the next phase still runs.
      syncEngine::uploadUnlessBehind(*progress, documentHash, result, remote.percentage);
    }
  }

  if (!gate.pass(why)) return why;

  notify(options, Phase::READING_DATA);
  {
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(options.renderer);
    syncEngine::syncExtensions(options.bookPath, documentHash);
  }
  return Result::DONE;
}

}  // namespace wakeSync

#endif
