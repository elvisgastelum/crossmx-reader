#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "network/WifiJoin.h"
#include "readingstats/dating/Dating.h"

// One sync for every trigger: clock, statistics up, book, statistics down, always in this order. The process owns the
// order, the time limit, the stop, the one Wi-Fi join and the one dating of held sessions; the steps do the requests.
//
// Main task only, outside any RenderLock or FrameBufferLoan, with the SD card mounted. It blocks until the run ends.
// It uses no heap of its own.
namespace syncProcess {

enum class Trigger : uint8_t { SLEEP, WAKE_SPLASH, SILENT_WAKE, MANUAL };

enum class StepId : uint8_t { CLOCK, STATS_UP, BOOK, STATS_DOWN };
constexpr size_t STEP_COUNT = 4;

// What a step cannot run without. A step that misses one is skipped, not failed; only a missing network fails it.
enum Need : uint8_t {
  NEED_WIFI = 1 << 0,      // the process joins before the first step that needs it
  NEED_DISPLAY = 1 << 1,   // a screen the user is looking at
  NEED_RENDERER = 1 << 2,  // a started GfxRenderer, for layout or its framebuffer
  NEED_BOOK = 1 << 3,      // a document hash or the path to get one
  NEED_NO_TIME = 1 << 4,   // a board that must ask the network for the time: see asksForTime()
};

enum class Status : uint8_t {
  PENDING,
  RUNNING,  // includes the Wi-Fi join before the step
  DONE,
  SKIPPED,     // nothing to do here; StepResult::skip says why. Not a problem to show.
  FAILED,      // tried without success, or no Wi-Fi network
  UNFINISHED,  // not started, or cut by the limit or a stop. The next run carries on.
};

enum class Skip : uint8_t {
  NONE,
  NO_STEP,  // the caller gave no such step
  NO_DISPLAY,
  NO_RENDERER,
  NO_BOOK,
  TIME_SET,     // the clock chip already holds the time
  EARLIER_RUN,  // before Context::startAt
  NO_ACCOUNT,   // from here on: only a step itself returns these
  UNSUPPORTED,  // the server has no such endpoint
  NOTHING_TO_DO,
};

struct StepResult {
  Status status = Status::PENDING;
  Skip skip = Skip::NONE;  // with SKIPPED only
};

// What a running step may use. The fields have the meaning of the same ones in wifiJoin::Options.
struct StepInput {
  uint32_t limitMs;       // what is left of the run when the step starts; 0 = no limit
  wifiJoin::StopFn stop;  // never null. Once true it stays true.
  void* stopContext;
};

// Wi-Fi is up for a step with NEED_WIFI, with power save off, and stays up afterwards: a step neither joins nor turns
// the radio off, and it does not date held sessions. Returns DONE, SKIPPED, FAILED, or UNFINISHED when the limit or
// the stop cut it.
using StepFn = StepResult (*)(void* context, const StepInput& input);

struct Step {
  StepFn run = nullptr;
  void* context = nullptr;
  uint8_t needs = 0;  // Need bits
};

struct Steps {
  Step clock;
  Step statsUp;
  Step book;
  Step statsDown;
};

// When more than one applies, the later value wins.
enum class Outcome : uint8_t {
  DONE,        // every step is done or skipped
  UNFINISHED,  // a step is left for the next run
  FAILED,
  NO_WIFI,    // no saved network could be joined
  STOPPED,    // Context::stop ended a run that is not manual
  CANCELLED,  // Context::stop ended a manual run
};

struct Report {
  Outcome outcome = Outcome::DONE;
  StepResult steps[STEP_COUNT];
  // The first step after the clock that is FAILED or UNFINISHED; CLOCK when there is none.
  StepId resumeAt = StepId::CLOCK;

  const StepResult& operator[](const StepId id) const { return steps[static_cast<size_t>(id)]; }
};

struct Context {
  Trigger trigger;
  wifiJoin::Pick pick;
  uint32_t startedAt;   // millis() that limitMs counts from
  uint32_t limitMs;     // no step starts after it; 0 = none
  size_t datingPasses;  // see dating::dateAndPublish

  uint8_t has = 0;         // NEED_DISPLAY, NEED_RENDERER and NEED_BOOK bits: what this run can offer
  bool clockChip = false;  // the board keeps the time in a clock chip
  bool timeSet = false;    // and that chip has been set
  // Where an earlier run stopped (Report::resumeAt), only while no reading was added since: the steps before it are
  // skipped, except the clock, which follows its own rule in every run.
  StepId startAt = StepId::CLOCK;

  wifiJoin::StopFn stop = nullptr;  // polled between steps and by the steps
  void* stopContext = nullptr;
  // After each change of a step's status, with neither the render lock nor the framebuffer loan held: it may draw.
  void (*onStep)(void* context, StepId step, const Report& report) = nullptr;
  // After the dating and before the steps that send. Do not deliver plugin events here: a host that does not answer
  // would use up the run. Deliver them after the last step (onStep), while Wi-Fi is up.
  void (*onDated)(void* context, const dating::Result& result) = nullptr;
  void* listenerContext = nullptr;  // for onStep and onDated
};

// The context of a trigger with its time limit, Wi-Fi pick policy and dating passes. The caller fills in the rest.
Context contextFor(Trigger trigger, uint32_t startedAt);

// The clock step runs in every run without a clock chip, and with one only while its time is not set.
constexpr bool asksForTime(const bool clockChip, const bool timeSet) { return !clockChip || !timeSet; }

// The one rule of the Automatic Sync setting (KOREADER_STORE.getSyncOnSleep()). Off: no trigger but the user's own
// sync may turn Wi-Fi on, not even for the time of a board without a clock chip. Ask before run(), which does not.
// Pass the setting of a loaded store: a silent wake has not loaded it, and a file that cannot be read counts as off.
constexpr bool settingAllowsWifi(const Trigger trigger, const bool automaticSync) {
  return automaticSync || trigger == Trigger::MANUAL;
}

// Joins at most once, and not at all when Wi-Fi is already up. With a network, held sessions are dated once: after the
// clock step and before anything is sent. Turns the radio off at the end only when this run tried to join.
// A run that leaves nothing for the next one restarts syncAge.
Report run(const Context& context, const Steps& steps);

}  // namespace syncProcess

#endif
