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
#include <utility>

#include "SyncEngine.h"
#include "WakeDecision.h"
#include "activities/RenderLock.h"
#include "activities/reader/EpubReaderUtils.h"

namespace wakeSync {

namespace {
// Metadata only, as the manual sync does. Null when the book cannot be loaded.
std::shared_ptr<Epub> loadBook(const std::string& bookPath) {
  auto epub = std::make_shared<Epub>(bookPath, "/.crosspoint");
  epub->setupCacheDir();
  if (epub->load(false, true)) return epub;
  LOG_ERR("SYNC", "Wake sync: could not load the book");
  return nullptr;
}

struct Local {
  CrossPointPosition position;
  KOReaderProgress progress;  // as the upload of Sync On Sleep would send it
  bool finished;
};

// The position saved by the reader. Nothing when the book has no valid saved position. Frees the book before it
// returns: the request needs the memory.
std::optional<Local> readLocal(const std::string& bookPath) {
  const auto epub = loadBook(bookPath);
  if (!epub) return std::nullopt;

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
  const bool finished = position.spineIndex >= spineCount;
  if (finished) {
    position = {spineCount - 1, 1, 2};
    position.hasResolvedSpineIndex = true;
  }
  return Local{
      position,
      syncEngine::localProgress("", bookPath, epub.get(), position, ProgressMapper::toSavedProgress(epub, position)),
      finished};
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

// Each record is kept under its own document id: a later upload under the configured id must not hide the answer to a
// record of the other match method. Without an own entry, the book's entry under the configured id decides.
seenRecords::Match matchHandled(const std::string& documentHash, const KOReaderProgress& remote) {
  const auto record = seenRecords::make(remote.progress, remote.percentage, remote.timestamp);
  const auto own = seenRecords::match(remote.document, record);
  if (own != seenRecords::Match::NONE || remote.document == documentHash) return own;
  return seenRecords::match(documentHash, record);
}

bool savePage(const Epub& epub, const CrossPointPosition& position) {
  std::optional<uint32_t> offset;
  if (position.hasVisibleTextOffset) offset = position.visibleTextOffset;
  return EpubReaderUtils::saveProgress(epub, position.spineIndex, position.pageNumber, 0, offset);
}

// The progress phase. The caller holds the render lock and the framebuffer loan. False: the gate closed, `why` says it.
bool syncProgress(const Options& options, const Gate& gate, const std::string& documentHash, Continuation& continuation,
                  Result& why) {
  std::optional<Local> local = readLocal(options.bookPath);
  if (!local) {
    LOG_INF("SYNC", "Wake sync: no saved position to sync");
    return true;
  }
  // The book is freed now: check the memory for the request.
  if (!gate.pass(why)) return false;

  const bool smart = KOREADER_STORE.getSyncBehavior() == KOReaderSyncBehavior::SMART;
  syncEngine::Pull pull;
  pull.documentHash = documentHash;
  syncEngine::fetchProgress(options.bookPath, smart, pull);

  Action action = Action::KEEP;
  {
    std::shared_ptr<Epub> epub;
    auto comparison = ProgressComparison::Unknown;
    auto seen = seenRecords::Match::NONE;
    if (pull.result == KOReaderSyncClient::OK && (epub = loadBook(options.bookPath))) {
      const auto compared = syncEngine::compareRemote(epub, options.renderer, local->position,
                                                      local->progress.percentage, pull.remote, pull.alternate);
      comparison = compared.decision;
      continuation.position = compared.position;
      if (comparison == ProgressComparison::RemoteAhead) {
        seen = matchHandled(documentHash, pull.remote);
      }
    }
    action = decide(pull.result, comparison, local->finished, seen, smart);
    LOG_INF("SYNC", "Wake sync: result=%d comparison=%d seen=%d action=%d local=%.4f remote=%.4f", pull.result,
            static_cast<int>(comparison), static_cast<int>(seen), static_cast<int>(action), local->progress.percentage,
            pull.remote.percentage);

    if (action == Action::MOVE && !savePage(*epub, continuation.position)) action = Action::KEEP;
  }

  switch (action) {
    case Action::UPLOAD: {
      // The book was loaded again for the comparison.
      if (!gate.pass(why)) return false;
      local->progress.document = documentHash;
      [[maybe_unused]] const KOReaderSyncClient::Error uploaded = syncEngine::push(local->progress);
      LOG_INF("SYNC", "Progress upload result=%d", uploaded);
      break;
    }
    case Action::MOVE:
    case Action::REMEMBER:
      // After the page: a power cut in between only means that both sides are equal at the next wake.
      syncEngine::rememberHandled(pull.remote);
      break;
    case Action::ASK:
    case Action::KEEP:
      break;
  }
  if (action == Action::MOVE || action == Action::ASK) {
    continuation.kind = action == Action::MOVE ? Continuation::Kind::MOVED : Continuation::Kind::ASK;
    continuation.localPercentage = local->progress.percentage;
    continuation.remote = std::move(pull.remote);
  }
  return true;
}
}  // namespace

bool wanted(const std::string& bookPath) {
  return KOREADER_STORE.hasCredentials() && FsHelpers::hasEpubExtension(bookPath);
}

// Runs on the loop task only: SyncDeadline is not thread-safe. Progress goes first, unlike pull() which syncs the
// extensions first: with a short limit the position matters most.
Result run(const Options& options, Continuation& continuation) {
  continuation = Continuation{};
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
  {
    // The X4 is a C3: the chapter mapper and SyncRequest borrow the framebuffer.
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(options.renderer);
    // A failed request only leaves the position as it is; the next phase still runs.
    if (!syncProgress(options, gate, documentHash, continuation, why)) return why;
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

bool continueThere(const std::string& bookPath, const Continuation& continuation) {
  // Only the cache folder of the book is needed, so it is not loaded.
  const Epub epub(bookPath, "/.crosspoint");
  if (!savePage(epub, continuation.position)) return false;
  syncEngine::rememberHandled(continuation.remote);
  return true;
}

void stayHere(const Continuation& continuation) { syncEngine::rememberHandled(continuation.remote); }

}  // namespace wakeSync

#endif
