#pragma once

#if CROSSMX_READING_STATS  // crossmx: reading-stats

#include <CrossPointPosition.h>
#include <KOReaderSyncClient.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "network/WifiJoin.h"
#include "readingstats/sync/SyncProcess.h"

class GfxRenderer;
namespace syncEngine {
struct Pull;
}

// The book sync: progress of one EPUB, then its reading data, with Wi-Fi up already and under one time limit. Loop
// task only. It also continues from another device: see WakeDecision.h. The shared sync process runs it as its book
// step, for the "Syncing device" page at wake. A wake with no screen splits the work: fetchStep() fetches, and
// applyKept() decides later, without Wi-Fi or a time limit.
namespace wakeSync {

enum class Phase : uint8_t { PROGRESS, READING_DATA };

enum class Result : uint8_t {
  DONE,         // both phases ran; reading data that was not sent stays queued
  FAILED,       // both phases ran, but the progress or the clippings did not sync; the next run tries again
  NO_DOCUMENT,  // the document id could not be calculated
  STOPPED,      // options.stop asked to end the run
  TIME_LIMIT,   // the limit ran out before a phase
  LOW_MEMORY,   // too little heap for a TLS connection before a phase
};

// The same floor as SyncRequest::ready().
constexpr size_t MIN_FREE = 40000;
constexpr size_t MIN_BLOCK = 20000;

struct Options {
  GfxRenderer& renderer;
  const std::string& bookPath;
  uint32_t startedAt;  // millis() at the start of the page; limitMs counts from it
  uint32_t limitMs;    // 0 = none
  wifiJoin::StopFn stop = nullptr;
  // Called before each phase with neither the render lock nor the framebuffer loan held, so it may draw.
  void (*onPhase)(void* context, Phase phase) = nullptr;
  void* context = nullptr;  // for stop and onPhase
  bool canAsk = true;       // false: a question is kept for the next time the book opens (KEPT)
};

// A further position of the server that this run took over (MOVED), that the user must choose about (ASK), or that
// waits in the pending-position file to be asked about later (KEPT).
struct Continuation {
  enum class Kind : uint8_t { NONE, MOVED, ASK, KEPT };
  Kind kind = Kind::NONE;
  float localPercentage = 0.0f;   // before a move, and for "Stay"; 0.0 to 1.0
  KOReaderProgress remote{};      // without the name and id of the other device
  CrossPointPosition position{};  // the server's position in the local book
  CrossPointPosition local{};     // the position before a move
  std::string book;               // the document id under the configured match method
};

// A book sync is wanted when a server is set up and the book is an EPUB. Sync On Sleep is not asked.
bool wanted(const std::string& bookPath);

// Compares the saved position with the server's: uploads it, or takes the server's page over (MOVED: already saved,
// with the old position in the pending-position file for "Go back"), or leaves the choice to the caller (ASK). Then
// syncs the extensions. `continuation` is valid for every result. The caller has Wi-Fi up and turns it off afterwards.
// Firmware code uses bookStep(); this is its body, public for the host tests.
Result run(const Options& options, Continuation& continuation);

// run() as the book step of the shared process. Read `continuation` only after syncProcess::run has returned: the
// question must not hold up the steps that follow. Both objects must outlive the process run.
struct BookStep {
  GfxRenderer& renderer;
  const std::string& bookPath;
  bool canAsk;  // false when the trigger has no screen for the question, or does not open this book
  Continuation continuation{};
};
syncProcess::Step bookStep(BookStep& step);

// The book step for a wake with no screen: fetches the newest progress record of the book and keeps it in the
// pending-position file for applyKept(). It uses no renderer or framebuffer, does not load the book, changes no page
// and uploads nothing. A record that was handled before, or that is older than the handled or the kept one, is not
// kept. Whether the record is further than the page here is only known in applyKept(). KOREADER_STORE must be loaded,
// as automaticSync::allowsWifi() does; without it the step is skipped as NO_ACCOUNT.
struct FetchStep {
  const std::string& bookPath;  // the last open book
  bool kept = false;            // a record of this book waits in the file; false does not mean the file is empty
};
// `step` must outlive the process run.
syncProcess::Step fetchStep(FetchStep& step);

// For Sync On Sleep, which never moves the page: keeps the further record of `pull` for applyKept(), by the rules of
// fetchStep(). `pull` holds only the answer for the configured match method. False: it could not be saved.
bool keepForOpen(syncEngine::Pull& pull);

// Decides about the record in the pending-position file as run() does about the server's, without Wi-Fi: Smart Sync
// moves (MOVED), Ask Every Time asks (ASK, or KEPT with canAsk off), and a record that is not further, was
// handled before or belongs to a book finished here is removed. Call it before the reader reads the saved page, with
// neither the render lock nor the framebuffer loan held, and draw the whole screen afterwards: the loan overwrites the
// framebuffer. Quick when nothing is kept. False: the book or its saved page could not be read, or the result could not
// be saved; the record stays for the next time. True does not prove that no record is left: an error of the
// pending-position file itself is only logged.
bool applyKept(GfxRenderer& renderer, const std::string& bookPath, bool canAsk, Continuation& continuation);

// The two answers to ASK. Neither needs Wi-Fi, and the same server record is not asked about again.
//
// Saves the server's page as the book's position, as a move does. False: it could not be saved. A kept
// question is asked again when the book opens next, any other at the next sync.
bool continueThere(const std::string& bookPath, const Continuation& continuation);
void stayHere(const Continuation& continuation);
// No answer now: keeps the question of an ASK for the next time the book opens (KEPT). False: it could not be saved,
// and the next sync asks again.
bool keepForLater(Continuation& continuation);

}  // namespace wakeSync

#endif
