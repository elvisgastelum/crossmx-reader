#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>
#include <string>

#include "SyncProcess.h"
#include "readingstats/power/SleepPolicy.h"
#include "sync/WakeSync.h"

class GfxRenderer;

// The sync of the "Syncing device" page: the shared process with the wake-splash trigger, so clock, statistics up, book
// and statistics down within 20 s from the start of the page. It draws nothing. What was not sent stays queued on the
// SD card for the next run of any trigger. power/SplashRun.h decides whether the page shows at all.
namespace splashSync {

// How the page leaves for the wake target.
enum class End : uint8_t {
  RESTART_KEEPING_SCREEN,  // gives the Wi-Fi memory back
  OPEN_DIRECTLY,
};

// A restart clears the controller of the X3 panel and cycles the power rails of a touch board. A board that was not
// detected for sure can be an X3.
constexpr End endOn(const sleepPolicy::Board board) {
  return board == sleepPolicy::Board::X4 ? End::RESTART_KEEPING_SCREEN : End::OPEN_DIRECTLY;
}

struct Result {
  // Outcome::STOPPED after a press of the power button: open the wake target without a question on the page.
  syncProcess::Report report;
  // ASK only when the wake opens this book. MOVED also with a run that was stopped or did not finish.
  wakeSync::Continuation continuation;
  End end = End::OPEN_DIRECTLY;  // endOn() of the board
  bool bookLineHidden = true;    // there is no book to sync. For the statistics line see statsSteps::lineHidden().
};

struct Options {
  GfxRenderer& renderer;
  const std::string& bookPath;  // the last open book, also when the wake goes to Home; may be empty
  bool toBook;                  // the wake opens this book, so a question about it can be asked now
  uint32_t startedAt;           // millis() at the start of the page
  sleepPolicy::Board board;     // clockPolicy::board()
  wifiJoin::StopFn stop = nullptr;
  void* stopContext = nullptr;
  // After each change of a step's status, as in syncProcess::Context: it may draw. RUNNING is the current step. The
  // continuation of `result` is not filled in yet.
  void (*onStep)(void* context, syncProcess::StepId step, const Result& result) = nullptr;
  void* context = nullptr;
};

// Whether the run will sync this book: an account, an EPUB, and the file is there. For the first paint.
bool syncsBook(const std::string& bookPath);

// A question for a wake to Home, or in a run that was stopped, is kept in the pending-position file until the reader
// asks it when the book opens. When the server could not be asked, a position kept by an earlier run is applied here,
// without Wi-Fi.
//
// Starts the 3 hours of the splash rule again, whatever the outcome. Returns with the radio off when it joined.
//
// Main task only, after splashRun::start() said yes, outside any RenderLock or FrameBufferLoan. Draw the whole screen
// afterwards: a loan returns the framebuffer white.
void run(const Options& options, Result& result);

}  // namespace splashSync

#endif
