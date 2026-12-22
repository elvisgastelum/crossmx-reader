#if CROSSMX_READING_STATS
#include "SyncSplashActivity.h"

#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>
#include <string>
#include <utility>

#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/ActivityManager.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/ui/SleepStyleFull.h"
#include "util/PowerButtonClickInput.h"

namespace readingstats {

namespace {
// Longer than the button debounce: a press made during the sync reaches the main loop only after it.
constexpr uint32_t QUIET_MS = 150;

bool powerPressed(void*) { return gpio.isPowerButtonPhysicallyPressed(); }

const char* stepText(const syncProcess::StepId step) {
  switch (step) {
    case syncProcess::StepId::CLOCK:
      break;
    case syncProcess::StepId::BOOK:
      return tr(STR_SYNC_PROGRESS);
    case syncProcess::StepId::STATS_UP:
    case syncProcess::StepId::STATS_DOWN:
      return tr(STR_RS_SYNCING);
  }
  return tr(STR_RS_SYNCING_DEVICE);
}

// Until SV2-23 the page has one line for the whole run.
const char* resultText(const syncProcess::Report& report) {
  // A chip that was set before the run says nothing about this one.
  const bool synced = report.outcome == syncProcess::Outcome::DONE ||
                      report[syncProcess::StepId::CLOCK].status == syncProcess::Status::DONE;
  return synced ? tr(STR_CLOCK_SYNC_OK) : tr(STR_CLOCK_SYNC_FAIL);
}
}  // namespace

SyncSplashActivity::SyncSplashActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool toBook)
    : Activity("SyncSplash", renderer, mappedInput), toBook_(toBook) {}

void SyncSplashActivity::onEnter() {
  Activity::onEnter();
  startedAt_ = millis();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  if (!loadSyncSplashPage(toBook_ ? APP_STATE.openEpubPath : std::string(), page_)) {
    LOG_ERR("SPL", "Splash page did not load");
  }
  status_ = tr(STR_RS_SYNCING_DEVICE);
}

// The Home gesture leaves without leave().
void SyncSplashActivity::onExit() {
  if (result_.continuation.kind == wakeSync::Continuation::Kind::ASK) wakeSync::keepForLater(result_.continuation);
  splashRun::ended();
  Activity::onExit();
}

void SyncSplashActivity::prepareForSleep() {
  // enterDeepSleep() set this from isReaderActivity() and saves it after this call.
  if (toBook_) APP_STATE.lastSleepFromReader = true;
  // No answer until the device sleeps means "Stay here".
  if (state_ == State::Question) {
    wakeSync::stayHere(result_.continuation);
    result_.continuation.kind = wakeSync::Continuation::Kind::NONE;
  }
  splashRun::ended();
}

void SyncSplashActivity::render(RenderLock&&) {
  drawSyncSplashPage(renderer, page_, status_);
  // The first paint replaces the sleep picture; later ones only change the status line.
  if (question_.processRender(renderer, mappedInput)) return;
  renderer.displayBuffer(firstPaint_ ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstPaint_ = false;
}

void SyncSplashActivity::loop() {
  switch (state_) {
    case State::Paint:
      requestUpdateAndWait();
      state_ = State::AwaitRelease;
      return;

    case State::AwaitRelease:
      // The press that woke the device may still be held; the main loop must see its release.
      if (mappedInput.isPowerHeld() && millis() - startedAt_ < splashRun::LIMIT_MS) return;
      sync();
      return;

    case State::Question:
      if (!inputOpen_) {
        inputOpen_ = inputQuiet();
        return;
      }
      question_.handleInput(mappedInput, [this] {
        if (question_.isActive()) requestUpdate();
      });
      if (!question_.isActive()) answer(continueChosen_);
      return;

    case State::PowerPress:
      // The main loop handles the press before this runs; a long hold sleeps.
      if (mappedInput.isPowerHeld()) {
        lastHeld_ = millis();
        return;
      }
      // A click that means sleep (a double click) must still reach the main loop.
      if (millis() - lastHeld_ >= PowerButtonClickInput::DOUBLE_CLICK_MS + 100) leave();
      return;

    case State::Leaving:
      if (inputQuiet()) leave();
      return;

    case State::Left:
      // Still here: the reader could not be opened.
      activityManager.goHome();
      return;
  }
}

void SyncSplashActivity::sync() {
  const std::string& book = APP_STATE.openEpubPath;
  splashSync::run({.renderer = renderer,
                   .bookPath = book,
                   .toBook = toBook_,
                   .startedAt = startedAt_,
                   .board = clockPolicy::board(),
                   .stop = powerPressed,
                   .onStep =
                       [](void* context, const syncProcess::StepId step, const splashSync::Result& result) {
                         if (result.report[step].status != syncProcess::Status::RUNNING) return;
                         static_cast<SyncSplashActivity*>(context)->showStatus(stepText(step));
                       },
                   .context = this},
                  result_);
  const bool stopped = result_.report.outcome == syncProcess::Outcome::STOPPED;
  {
    RenderLock lock;
    // The clock and the sessions may have changed.
    if (!stopped && !loadSyncSplashPage(toBook_ ? book : std::string(), page_)) {
      LOG_ERR("SPL", "Splash page did not reload");
    }
    status_ = "";  // the run overwrote the framebuffer: draw the next line in any case
  }
  using Kind = wakeSync::Continuation::Kind;
  const bool moved = result_.continuation.kind == Kind::MOVED;
  if (stopped) {
    if (moved) showStatus(movedLine());
    enterPowerPress();
    return;
  }
  if (result_.continuation.kind == Kind::ASK) {
    ask();
    return;
  }
  finish(moved ? movedLine() : resultText(result_.report));
}

void SyncSplashActivity::showStatus(const char* text) {
  if (status_ == text) return;
  {
    RenderLock lock;
    status_ = text;
  }
  requestUpdateAndWait();
}

// A press or touch made during the sync must not reach the question or the wake target.
bool SyncSplashActivity::inputQuiet() {
  using Button = MappedInputManager::Button;
  for (const Button button : {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down,
                              Button::PageBack, Button::PageForward}) {
    if (mappedInput.isPressed(button)) lastHeld_ = millis();
  }
  int x = 0;
  int y = 0;
  if (mappedInput.isScreenTouchHeld(x, y)) lastHeld_ = millis();
  return millis() - lastHeld_ >= QUIET_MS;
}

void SyncSplashActivity::enterPowerPress() {
  state_ = State::PowerPress;
  lastHeld_ = millis();
}

void SyncSplashActivity::finish(const char* text) {
  showStatus(text);
  if (result_.end == splashSync::End::RESTART_KEEPING_SCREEN) {
    leave();  // setup() absorbs held buttons
    return;
  }
  state_ = State::Leaving;
  lastHeld_ = millis();
}

const char* SyncSplashActivity::movedLine() {
  char from[12];
  char to[12];
  snprintf(from, sizeof(from), "%.2f%%", static_cast<double>(result_.continuation.localPercentage * 100));
  snprintf(to, sizeof(to), "%.2f%%", static_cast<double>(result_.continuation.remote.percentage * 100));
  snprintf(movedLine_, sizeof(movedLine_), tr(STR_RS_SYNC_MOVED), from, to);
  return movedLine_;
}

void SyncSplashActivity::ask() {
  char here[16];
  char there[16];
  snprintf(here, sizeof(here), " %.2f%%", static_cast<double>(result_.continuation.localPercentage * 100));
  snprintf(there, sizeof(there), " %.2f%%", static_cast<double>(result_.continuation.remote.percentage * 100));
  std::string body = std::string(tr(STR_LOCAL_LABEL)) + here + "\n" + tr(STR_REMOTE_LABEL) + there;
  const char* const options[] = {tr(STR_RS_SYNC_CONTINUE_THERE), tr(STR_RS_SYNC_STAY_HERE)};
  {
    RenderLock lock;
    status_ = "";  // the button hints take the place of the status line
    question_.showMessage(tr(STR_PROGRESS_FOUND), body.c_str(), options, 2, 0,
                          [this](const int option) { continueChosen_ = option == 0; });
  }
  state_ = State::Question;
  requestUpdateAndWait();
  lastHeld_ = millis();
}

void SyncSplashActivity::answer(const bool continueThere) {
  const char* text = resultText(result_.report);
  if (!continueThere) {
    wakeSync::stayHere(result_.continuation);
  } else if (wakeSync::continueThere(APP_STATE.openEpubPath, result_.continuation)) {
    text = movedLine();
  } else {
    text = tr(STR_SAVE_PROGRESS_FAILED);
  }
  result_.continuation.kind = wakeSync::Continuation::Kind::NONE;  // answered
  finish(text);
}

void SyncSplashActivity::leave() {
  splashRun::ended();
#if FREEINK_DEVICE_X4
  if (result_.end == splashSync::End::RESTART_KEEPING_SCREEN) {
    silentRestartKeepingScreen(toBook_);
    return;
  }
#endif
  state_ = State::Left;
  if (!toBook_) {
    activityManager.goHome();
    return;
  }
  // As setup() does for a wake into the book: no boot loop when the book does not load.
  std::string path = std::move(APP_STATE.openEpubPath);
  APP_STATE.openEpubPath.clear();
  APP_STATE.readerActivityLoadCount++;
  APP_STATE.saveToFile();
  activityManager.goToReader(std::move(path));
}

bool startSyncSplash(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool userWake, const bool toBook) {
  if (!splashRun::start(userWake)) return false;
  auto activity = makeUniqueNoThrow<SyncSplashActivity>(renderer, mappedInput, toBook);
  if (!activity) {
    LOG_ERR("SPL", "Out of memory for the splash page");
    splashRun::ended();
    return false;
  }
  activityManager.replaceActivity(std::move(activity));
  return true;
}

}  // namespace readingstats

#endif
