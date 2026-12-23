#if CROSSMX_READING_STATS  // crossmx: reading-stats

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
#include "readingstats/sync/PendingPosition.h"
#include "readingstats/sync/StepLimit.h"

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

// The position saved by the reader. Nothing when the book has no valid saved position, or, with `failed` set, when
// the book or the position could not be read. Frees the book before it returns: the request needs the memory.
std::optional<Local> readLocal(const std::string& bookPath, bool& failed) {
  failed = true;
  const auto epub = loadBook(bookPath);
  if (!epub) return std::nullopt;

  // Layout: EpubReaderUtils::saveProgress.
  uint8_t data[10];
  HalFile file;
  const std::string path = epub->getCachePath() + "/progress.bin";
  if (!Storage.openFileForRead("SYNC", path, file)) {
    failed = Storage.exists(path.c_str());
    return std::nullopt;
  }
  const size_t size = file.size();
  if (size != 4 && size != 6 && size != 10) {
    failed = false;
    return std::nullopt;
  }
  if (file.read(data, size) != static_cast<int>(size)) return std::nullopt;
  file.close();
  failed = false;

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
  uint32_t startedAt;
  uint32_t limitMs;  // 0 = none
  wifiJoin::StopFn stop;
  void* context;

  bool outOfTime() const { return limitMs != 0 && static_cast<uint32_t>(millis()) - startedAt >= limitMs; }

  bool pass(Result& why) const {
    if (stop && stop(context)) {
      why = Result::STOPPED;
    } else if (outOfTime()) {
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

Gate gateOf(const Options& options) { return {options.startedAt, options.limitMs, options.stop, options.context}; }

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

// Saves the server's page and stores the old one for "Go back". False: not moved, the next sync tries again.
// The order is safe at every power cut. An older "Go back" goes first: it must not outlive this move. The page comes
// before the new "Go back", so there is none for a move that did not happen. The handled record goes last: a cut
// before it only means that both sides are equal at the next sync.
bool move(const Epub& epub, const Continuation& continuation) {
  if (!pendingPosition::moveUsed(continuation.book) || !savePage(epub, continuation.position)) return false;
  const CrossPointPosition& old = continuation.local;
  pendingPosition::Move record{.spineIndex = static_cast<uint16_t>(old.spineIndex),
                               .pageNumber = static_cast<uint16_t>(old.pageNumber),
                               .pageCount = static_cast<uint16_t>(old.totalPages),
                               .oldPercentage = continuation.localPercentage,
                               .newPercentage = continuation.remote.percentage};
  if (old.hasVisibleTextOffset) record.visibleTextOffset = old.visibleTextOffset;
  if (!pendingPosition::recordMove(continuation.book, record)) {
    LOG_ERR("SYNC", "No way back stored for the move");
    pendingPosition::clearRemote(continuation.book);  // recordMove does it too; removing the file needs no free space
  }
  syncEngine::rememberHandled(continuation.remote);
  return true;
}

bool keepRecord(const std::string& book, const KOReaderProgress& remote) {
  pendingPosition::RemotePosition kept{.document = remote.document,
                                       .progress = remote.progress,
                                       .percentage = remote.percentage,
                                       .timestamp = remote.timestamp};
  if (remote.position) {
    kept.hints = pendingPosition::PageHints{.spineIndex = remote.position->spineIndex,
                                            .pageNumber = remote.position->pageNumber,
                                            .totalPages = remote.position->totalPages,
                                            .paragraphIndex = remote.position->paragraphIndex};
  }
  return pendingPosition::keepRemote(book, kept);
}

// The reverse of keepRecord().
KOReaderProgress recordOf(const pendingPosition::RemotePosition& kept) {
  KOReaderProgress remote{};
  remote.document = kept.document;
  remote.progress = kept.progress;
  remote.percentage = kept.percentage;
  remote.timestamp = kept.timestamp;
  if (kept.hints) {
    auto& position = remote.position.emplace();
    position.pctQ = static_cast<uint32_t>(kept.percentage * 1000000.0f + 0.5f);
    position.spineIndex = kept.hints->spineIndex;
    position.pageNumber = kept.hints->pageNumber;
    position.totalPages = kept.hints->totalPages;
    position.paragraphIndex = kept.hints->paragraphIndex;
    position.xpath = kept.progress;  // the same text: the mapper then uses the hints without a second search
  }
  return remote;
}

// Compares the saved position with the record in `pull` and does everything that follows but the upload: UPLOAD is
// left to the caller. The caller holds the render lock and the framebuffer loan. `failed` is set when a file could not
// be read or written, or the pull failed.
Action settle(GfxRenderer& renderer, const std::string& bookPath, const Local& local, const bool canAsk,
              syncEngine::Pull& pull, Continuation& continuation, bool& failed) {
  const bool smart = KOREADER_STORE.getSyncBehavior() == KOReaderSyncBehavior::SMART;
  failed = pull.result != KOReaderSyncClient::OK && pull.result != KOReaderSyncClient::NOT_FOUND;
  Action action = Action::KEEP;
  {
    std::shared_ptr<Epub> epub;
    auto comparison = ProgressComparison::Unknown;
    auto seen = seenRecords::Match::NONE;
    if (pull.result == KOReaderSyncClient::OK) epub = loadBook(bookPath);
    if (epub) {
      const auto compared = syncEngine::compareRemote(epub, renderer, local.position, local.progress.percentage,
                                                      pull.remote, pull.alternate);
      comparison = compared.decision;
      continuation.position = compared.position;
      if (comparison == ProgressComparison::RemoteAhead) {
        seen = matchHandled(pull.documentHash, pull.remote);
      }
    } else if (pull.result == KOReaderSyncClient::OK) {
      failed = true;
    }
    action = decide(pull.result, comparison, local.finished, seen, smart);
    LOG_INF("SYNC", "Wake sync: result=%d comparison=%d seen=%d action=%d local=%.4f remote=%.4f", pull.result,
            static_cast<int>(comparison), static_cast<int>(seen), static_cast<int>(action), local.progress.percentage,
            pull.remote.percentage);

    // The server's newest answer is known and is not a question: an older kept one is out of date.
    const bool answered = pull.result == KOReaderSyncClient::NOT_FOUND || comparison != ProgressComparison::Unknown;
    if (answered && action != Action::MOVE && action != Action::ASK) pendingPosition::clearRemote(pull.documentHash);

    if (action == Action::MOVE || action == Action::ASK) {
      continuation.localPercentage = local.progress.percentage;
      continuation.local = local.position;
      continuation.book = pull.documentHash;
      continuation.remote = std::move(pull.remote);
      continuation.remote.device.clear();
      continuation.remote.deviceId.clear();
    }
    if (action == Action::MOVE) {
      if (move(*epub, continuation)) {
        continuation.kind = Continuation::Kind::MOVED;
      } else {
        failed = true;
      }
    }
  }

  switch (action) {
    case Action::REMEMBER:
      syncEngine::rememberHandled(pull.remote);
      break;
    case Action::ASK:
      if (canAsk) {
        continuation.kind = Continuation::Kind::ASK;
      } else if (keepRecord(continuation.book, continuation.remote)) {
        continuation.kind = Continuation::Kind::KEPT;
      } else {
        failed = true;
      }
      break;
    case Action::UPLOAD:
    case Action::MOVE:
    case Action::KEEP:
      break;
  }
  return action;
}

// The progress phase. The caller holds the render lock and the framebuffer loan. False: the gate closed, `why` says
// it. Otherwise `why` is DONE or FAILED.
bool syncProgress(const Options& options, const Gate& gate, const std::string& documentHash, Continuation& continuation,
                  Result& why) {
  bool failed = false;
  std::optional<Local> local = readLocal(options.bookPath, failed);
  if (!local) {
    if (failed) why = Result::FAILED;
    LOG_INF("SYNC", "Wake sync: no saved position to sync");
    return true;
  }
  // The book is freed now: check the memory for the request.
  if (!gate.pass(why)) return false;

  const bool smart = KOREADER_STORE.getSyncBehavior() == KOReaderSyncBehavior::SMART;
  syncEngine::Pull pull;
  pull.documentHash = documentHash;
  syncEngine::fetchProgress(options.bookPath, smart, pull);

  const Action action = settle(options.renderer, options.bookPath, *local, options.canAsk, pull, continuation, failed);
  if (action == Action::UPLOAD) {
    // The book was loaded again for the comparison.
    if (!gate.pass(why)) return false;
    local->progress.document = documentHash;
    const KOReaderSyncClient::Error uploaded = syncEngine::push(local->progress);
    LOG_INF("SYNC", "Progress upload result=%d", uploaded);
    failed = uploaded != KOReaderSyncClient::OK;
  }
  why = failed ? Result::FAILED : Result::DONE;
  return true;
}

syncProcess::StepResult runBookStep(void* context, const syncProcess::StepInput& input) {
  using syncProcess::Skip;
  using syncProcess::Status;
  auto& step = *static_cast<BookStep*>(context);
  step.continuation = Continuation{};
  if (!KOREADER_STORE.hasCredentials()) return {Status::SKIPPED, Skip::NO_ACCOUNT};
  if (!wanted(step.bookPath)) return {Status::SKIPPED, Skip::NOTHING_TO_DO};

  const Options options{.renderer = step.renderer,
                        .bookPath = step.bookPath,
                        .startedAt = static_cast<uint32_t>(millis()),
                        .limitMs = input.limitMs,
                        .stop = input.stop,
                        .context = input.stopContext,
                        .canAsk = step.canAsk};
  const Result result = run(options, step.continuation);
  // A limit or a stop during a request looks like a failed request, or like unsent reading data, which is only logged.
  if (result == Result::STOPPED || gateOf(options).outOfTime() || input.stop(input.stopContext)) {
    return {Status::UNFINISHED};
  }
  return {result == Result::DONE ? Status::DONE : Status::FAILED};
}

// Only when both times are known.
bool olderThan(const KOReaderProgress& remote, const int64_t timestamp) {
  return remote.timestamp != 0 && timestamp != 0 && remote.timestamp < timestamp;
}

// Keeps the fetched record for applyKept(). False: the file could not be read or written, or the text does not fit.
bool keepFetched(syncEngine::Pull& pull, bool& kept) {
  KOReaderProgress& remote = pull.remote;
  pendingPosition::RemotePosition stored;
  const bool hasStored = pendingPosition::loadRemote(pull.documentHash, stored);
  // No answer for the other match method: its kept record is still the newest one known.
  if (pull.alternateFailed && hasStored && stored.document != pull.documentHash) {
    if (pull.result == KOReaderSyncClient::NOT_FOUND) {
      remote = recordOf(stored);
      pull.result = KOReaderSyncClient::OK;
    } else {
      pull.alternate = recordOf(stored);
    }
  }
  // Without the book only the percentages can tell which record is further.
  if (pull.alternate &&
      selectRemoteRecord({}, remote.percentage, {}, pull.alternate->percentage) == RemoteRecordChoice::Alternate) {
    remote = std::move(*pull.alternate);
  }
  // The server's newest answer leaves nothing to continue from: an older kept record is out of date. Some servers
  // answer an unknown book with an empty record.
  if (pull.result == KOReaderSyncClient::NOT_FOUND || !(remote.percentage > 0.0f) ||
      matchHandled(pull.documentHash, remote) == seenRecords::Match::SAME) {
    return pendingPosition::clearRemote(pull.documentHash);
  }
  const auto handled = seenRecords::handled(remote.document);
  if (handled && olderThan(remote, handled->timestamp)) return true;
  if (hasStored && olderThan(remote, stored.timestamp)) {
    kept = true;
    return true;
  }
  kept = keepRecord(pull.documentHash, remote);
  return kept;
}

// KOReaderSyncClient collects the answer on the heap, so this step borrows no framebuffer, also on a C3. Only
// SyncRequest does, and it is not used here.
syncProcess::StepResult runFetchStep(void* context, const syncProcess::StepInput& input) {
  using syncProcess::Skip;
  using syncProcess::Status;
  auto& step = *static_cast<FetchStep*>(context);
  step.kept = false;
  if (!KOREADER_STORE.hasCredentials()) return {Status::SKIPPED, Skip::NO_ACCOUNT};
  if (!wanted(step.bookPath)) return {Status::SKIPPED, Skip::NOTHING_TO_DO};

  const Gate gate{static_cast<uint32_t>(millis()), input.limitMs, input.stop, input.stopContext};
  const StepLimit limit(input);

  syncEngine::Pull pull;
  pull.documentHash = syncEngine::documentId(step.bookPath);
  if (pull.documentHash.empty()) {
    LOG_ERR("SYNC", "Fetch: no document id");
    return {Status::FAILED};
  }
  Result why = Result::DONE;
  if (!gate.pass(why)) return {why == Result::LOW_MEMORY ? Status::FAILED : Status::UNFINISHED};

  syncEngine::fetchProgress(step.bookPath, KOREADER_STORE.getSyncBehavior() == KOReaderSyncBehavior::SMART, pull);
  const bool answered = pull.result == KOReaderSyncClient::OK || pull.result == KOReaderSyncClient::NOT_FOUND;
  const bool done = answered && keepFetched(pull, step.kept);
  LOG_INF("SYNC", "Fetch: result=%d kept=%d remote=%.4f", pull.result, step.kept,
          pull.result == KOReaderSyncClient::OK ? pull.remote.percentage : 0.0f);
  // As in runBookStep: a request that was cut looks like a failed one.
  if (gate.outOfTime() || input.stop(input.stopContext)) return {Status::UNFINISHED};
  return {done ? Status::DONE : Status::FAILED};
}
}  // namespace

bool wanted(const std::string& bookPath) {
  return KOREADER_STORE.hasCredentials() && FsHelpers::hasEpubExtension(bookPath);
}

// Runs on the loop task only: SyncDeadline is not thread-safe. Progress goes first, unlike pull() which syncs the
// extensions first: with a short limit the position matters most.
Result run(const Options& options, Continuation& continuation) {
  continuation = Continuation{};
  std::optional<SyncDeadline> deadline;
  if (options.limitMs != 0) {
    const uint32_t spent = static_cast<uint32_t>(millis()) - options.startedAt;
    if (spent >= options.limitMs) return Result::TIME_LIMIT;
    deadline.emplace(millis, options.limitMs - spent);
  }
  // Modem sleep can stall requests for seconds; the radio is turned off right after this work.
  WiFi.setSleep(false);

  const std::string documentHash = syncEngine::documentId(options.bookPath);
  if (documentHash.empty()) {
    LOG_ERR("SYNC", "Wake sync: no document id");
    return Result::NO_DOCUMENT;
  }

  const Gate gate = gateOf(options);
  Result why = Result::DONE;
  if (!gate.pass(why)) return why;

  notify(options, Phase::PROGRESS);
  {
    // The chapter mapper borrows the framebuffer, and on a C3 SyncRequest does too.
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(options.renderer);
    // A failed request only leaves the position as it is; the next phase still runs.
    if (!syncProgress(options, gate, documentHash, continuation, why)) return why;
  }
  Result result = why;

  if (!gate.pass(why)) return why;

  notify(options, Phase::READING_DATA);
  {
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(options.renderer);
    if (!syncEngine::syncExtensions(options.bookPath, documentHash)) result = Result::FAILED;
  }
  return result;
}

syncProcess::Step bookStep(BookStep& step) {
  return {runBookStep, &step, syncProcess::NEED_WIFI | syncProcess::NEED_RENDERER | syncProcess::NEED_BOOK};
}

syncProcess::Step fetchStep(FetchStep& step) {
  return {runFetchStep, &step, syncProcess::NEED_WIFI | syncProcess::NEED_BOOK};
}

bool keepForOpen(syncEngine::Pull& pull) {
  pull.alternateFailed = true;  // not asked for: a record kept from there may still be the further one
  bool kept = false;
  return keepFetched(pull, kept);
}

bool applyKept(GfxRenderer& renderer, const std::string& bookPath, const bool canAsk, Continuation& continuation) {
  continuation = Continuation{};
  // Most books open without the file, and the document id can cost reads across the whole book.
  if (!Storage.exists(pendingPosition::PATH) && !Storage.exists(pendingPosition::BACKUP_PATH)) return true;
  if (!wanted(bookPath)) return true;
  syncEngine::Pull pull;
  pull.documentHash = syncEngine::documentId(bookPath);
  pendingPosition::RemotePosition kept;
  if (pull.documentHash.empty()) return false;
  if (!pendingPosition::loadRemote(pull.documentHash, kept)) return true;
  pull.remote = recordOf(kept);

  RenderLock lock;
  GfxRenderer::FrameBufferLoan loan(renderer);
  bool failed = false;
  const std::optional<Local> local = readLocal(bookPath, failed);
  if (!local) return !failed;
  // Our page being further (UPLOAD) waits for the next sync.
  settle(renderer, bookPath, *local, canAsk, pull, continuation, failed);
  return !failed;
}

bool continueThere(const std::string& bookPath, const Continuation& continuation) {
  // Only the cache folder of the book is needed, so it is not loaded.
  const Epub epub(bookPath, "/.crosspoint");
  return move(epub, continuation);
}

void stayHere(const Continuation& continuation) {
  syncEngine::rememberHandled(continuation.remote);
  // An earlier run may have kept the same question.
  pendingPosition::clearRemote(continuation.book);
}

bool keepForLater(Continuation& continuation) {
  if (!keepRecord(continuation.book, continuation.remote)) return false;
  continuation.kind = Continuation::Kind::KEPT;
  return true;
}

}  // namespace wakeSync

#endif
