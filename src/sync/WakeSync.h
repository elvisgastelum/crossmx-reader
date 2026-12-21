#pragma once

#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4  // crossmx: reading-stats

#include <cstddef>
#include <cstdint>
#include <string>

#include "network/WifiJoin.h"

class GfxRenderer;

// The book sync of the "Syncing device" page: progress of the last open EPUB, then its reading data, with Wi-Fi up
// already and under one time limit. Loop task only.
namespace wakeSync {

enum class Phase : uint8_t { PROGRESS, READING_DATA };

enum class Result : uint8_t {
  DONE,         // both phases ran; a failed request is only logged, its data stays queued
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
  uint32_t limitMs;
  wifiJoin::StopFn stop = nullptr;
  // Called before each phase with neither the render lock nor the framebuffer loan held, so it may draw.
  void (*onPhase)(void* context, Phase phase) = nullptr;
  void* context = nullptr;  // for stop and onPhase
};

// A book sync is wanted when a server is set up and the book is an EPUB. Sync On Sleep is not asked.
bool wanted(const std::string& bookPath);

// Uploads the saved position unless the server is further ahead, then syncs the extensions. The caller has Wi-Fi up
// and turns it off afterwards.
Result run(const Options& options);

}  // namespace wakeSync

#endif
