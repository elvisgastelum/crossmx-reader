#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4
#include "SyncSplashActivity.h"

#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>
#include <string>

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
constexpr uint32_t QUESTION_QUIET_MS = 150;

bool powerPressed(void*) { return gpio.isPowerButtonPhysicallyPressed(); }

void showPhase(void* context, const wakeSync::Phase phase) {
  auto* const self = static_cast<SyncSplashActivity*>(context);
  self->showStatus(phase == wakeSync::Phase::PROGRESS ? tr(STR_SYNC_PROGRESS) : tr(STR_RS_SYNCING));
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

void SyncSplashActivity::prepareForSleep() {
  // enterDeepSleep() set this from isReaderActivity() and saves it after this call.
  if (toBook_) APP_STATE.lastSleepFromReader = true;
  // No answer until the device sleeps means "Stay here".
  if (state_ == State::Question) wakeSync::stayHere(continuation_);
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

    case State::AwaitRelease: {
      // The press that woke the device may still be held; the main loop must see its release.
      if (mappedInput.isPowerHeld() && millis() - startedAt_ < splashRun::LIMIT_MS) return;
      // A book sync follows the clock sync with Wi-Fi kept up.
      const bool withBook = toBook_ && wakeSync::wanted(APP_STATE.openEpubPath);
      const auto result = splashRun::sync(startedAt_, powerPressed, nullptr, withBook);
      if (result == clockSyncRun::Result::STOPPED) {
        enterPowerPress();
        return;
      }
      const bool synced = result == clockSyncRun::Result::SYNCED;
      {
        RenderLock lock;
        if (synced && !loadSyncSplashPage(toBook_ ? APP_STATE.openEpubPath : std::string(), page_)) {
          LOG_ERR("SPL", "Splash page did not reload");
        }
      }
      if (synced && withBook) {
        const auto bookResult = wakeSync::run({.renderer = renderer,
                                               .bookPath = APP_STATE.openEpubPath,
                                               .startedAt = startedAt_,
                                               .limitMs = splashRun::LIMIT_MS,
                                               .stop = powerPressed,
                                               .onPhase = showPhase,
                                               .context = this},
                                              continuation_);
        clockSyncRun::radioOff();
        if (bookResult == wakeSync::Result::STOPPED) {
          if (continuation_.kind == wakeSync::Continuation::Kind::MOVED) showStatus(movedLine());
          enterPowerPress();
          return;
        }
      }
      if (continuation_.kind == wakeSync::Continuation::Kind::ASK) {
        ask();
        return;
      }
      // Without a move the last line is about the clock only: data the book sync did not send stays queued.
      const bool moved = continuation_.kind == wakeSync::Continuation::Kind::MOVED;
      finish(moved ? movedLine() : synced ? tr(STR_CLOCK_SYNC_OK) : tr(STR_CLOCK_SYNC_FAIL));
      return;
    }

    case State::Question:
      if (!inputOpen_) {
        if (mappedInput.isPressed(MappedInputManager::Button::Confirm) ||
            mappedInput.isPressed(MappedInputManager::Button::Back)) {
          lastHeld_ = millis();
        }
        inputOpen_ = millis() - lastHeld_ >= QUESTION_QUIET_MS;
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
  }
}

void SyncSplashActivity::showStatus(const char* text) {
  {
    RenderLock lock;
    status_ = text;
  }
  requestUpdateAndWait();
}

void SyncSplashActivity::enterPowerPress() {
  state_ = State::PowerPress;
  lastHeld_ = millis();
}

void SyncSplashActivity::finish(const char* text) {
  showStatus(text);
  leave();
}

const char* SyncSplashActivity::movedLine() {
  char from[12];
  char to[12];
  snprintf(from, sizeof(from), "%.2f%%", static_cast<double>(continuation_.localPercentage * 100));
  snprintf(to, sizeof(to), "%.2f%%", static_cast<double>(continuation_.remote.percentage * 100));
  snprintf(movedLine_, sizeof(movedLine_), tr(STR_RS_SYNC_MOVED), from, to);
  return movedLine_;
}

void SyncSplashActivity::ask() {
  char here[16];
  char there[16];
  snprintf(here, sizeof(here), " %.2f%%", static_cast<double>(continuation_.localPercentage * 100));
  snprintf(there, sizeof(there), " %.2f%%", static_cast<double>(continuation_.remote.percentage * 100));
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
  const char* text = tr(STR_CLOCK_SYNC_OK);
  if (!continueThere) {
    wakeSync::stayHere(continuation_);
  } else if (wakeSync::continueThere(APP_STATE.openEpubPath, continuation_)) {
    text = movedLine();
  } else {
    text = tr(STR_SAVE_PROGRESS_FAILED);
  }
  finish(text);
}

void SyncSplashActivity::leave() {
  splashRun::ended();
  silentRestartKeepingScreen(toBook_);
}

bool startSyncSplash(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool userWake, const bool toBook) {
  // The page ends with a restart, which an X3 must not do. It has the same firmware, so only a confirmed X4 passes.
  if (clockPolicy::board() != sleepPolicy::Board::X4) return false;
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
