#pragma once

#include <KOReaderSyncClient.h>
#include <ProgressComparison.h>

#include <memory>
#include <optional>
#include <string>

class Epub;
class GfxRenderer;
struct SavedProgressPosition;

// One sync of one book with the configured server.
//
// Reading progress is the standard KOSync exchange (KOReaderSyncClient) and is
// all that a plain KOSync server ever receives. Servers that offer the
// CrossPoint Sync extensions also get clippings (when enabled), bookmarks, and
// reading sessions.
namespace syncEngine {

// The document id for the configured match method; empty when the book cannot be read.
std::string documentId(const std::string& bookPath);

// What the server holds at the start of a sync.
struct Pull {
  std::string documentHash;      // empty: the document id could not be calculated
  bool extensionsSynced = true;  // false: Sync Clippings is enabled and failed; progress was not fetched
  KOReaderSyncClient::Error result = KOReaderSyncClient::OK;  // NOT_FOUND: the server has no progress
  KOReaderProgress remote;
  // Smart sync only: the record stored under the other match method's id, for
  // the caller to compare once both positions can be mapped into the book.
  std::optional<KOReaderProgress> alternate;
#if CROSSMX_READING_STATS        // crossmx: reading-stats
  bool alternateFailed = false;  // no answer is known for the other match method; NOT_FOUND is one
#endif
};

// Syncs clippings, then bookmarks and reading sessions when the server offers them. False only when Sync
// Clippings is enabled and failed. pull() runs it first; C3 callers hold a FrameBufferLoan with rendering locked, as
// for pull().
bool syncExtensions(const std::string& bookPath, const std::string& documentHash);

// Syncs the extensions, then fetches remote progress. Bookmarks and reading
// sessions are best effort; what was not sent stays queued on the SD card.
// C3 callers hold a FrameBufferLoan with rendering locked until this returns.
Pull pull(const std::string& bookPath, bool smartSync);

// The progress part of pull(): documentHash must be set. Fills result, remote and alternate.
void fetchProgress(const std::string& bookPath, bool smartSync, Pull& pull);

// Uploads the position the user or smart sync chose, and stores an accepted record as handled.
KOReaderSyncClient::Error push(const KOReaderProgress& progress);

// Stores a server record as handled, under its own document id, for the book sync (readingstats/sync/SeenRecords.h).
// Also ends a kept question under that id (PendingPosition.h), as push() does. Does nothing in builds without reading
// statistics.
void rememberHandled(const KOReaderProgress& remote);

// Builds the upload for a local position: the rich position and book metadata
// are included when the server type and settings allow them. epub may be null;
// the metadata then carries the filename only.
KOReaderProgress localProgress(const std::string& documentHash, const std::string& bookPath, Epub* epub,
                               const CrossPointPosition& position, const SavedProgressPosition& saved);

struct RemoteComparison {
  ProgressComparison decision;
  CrossPointPosition position;  // the chosen server record, mapped into the local book
};

// Compares the local position with what pull() fetched. alternate replaces remote
// only when it is strictly further into the book, and is then moved from. epub must
// not be null. The chapter mapper borrows the framebuffer: the caller holds a
// FrameBufferLoan with rendering locked.
RemoteComparison compareRemote(const std::shared_ptr<Epub>& epub, GfxRenderer& renderer,
                               const CrossPointPosition& local, float localPercentage, KOReaderProgress& remote,
                               std::optional<KOReaderProgress>& alternate);

// Sync On Sleep. The reader records its book and position before sleep starts;
// syncOnSleep() runs after the reader has closed, when its memory is free.
void noteSleepBook(const std::string& bookPath, const CrossPointPosition& position);
// The reader may move a finished book while it closes; the recorded path follows it.
void sleepBookMoved(const std::string& from, const std::string& to);
bool sleepSyncPending();

// Maps the recorded position into the upload. The chapter mapper borrows the
// framebuffer: the caller holds a FrameBufferLoan with rendering locked, and
// nothing may be drawn from the framebuffer afterwards. False: nothing to sync.
bool prepareSleepSync();

// Syncs the recorded book without asking anything: extensions first, then the
// local position is uploaded unless the server is further ahead. That record is kept
// for the next open of the book; without reading statistics it is left for a manual
// sync. The caller has WiFi up; C3 callers also hold a FrameBufferLoan with rendering
// locked, as for pull(). False: it stopped before the progress, a progress request
// failed, or the further record could not be kept.
bool syncOnSleep();

}  // namespace syncEngine
