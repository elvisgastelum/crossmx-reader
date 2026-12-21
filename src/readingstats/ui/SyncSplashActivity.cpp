#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4
#include "SyncSplashActivity.h"

#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/ActivityManager.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/ui/SleepStyleFull.h"
#include "util/PowerButtonClickInput.h"

namespace readingstats {

namespace {
bool powerPressed(void*) { return gpio.isPowerButtonPhysicallyPressed(); }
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
  splashRun::ended();
}

void SyncSplashActivity::render(RenderLock&&) {
  drawSyncSplashPage(renderer, page_, status_);
  // The first paint replaces the sleep picture; later ones only change the status line.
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
      const auto result = splashRun::sync(startedAt_, powerPressed, nullptr);
      if (result == clockSyncRun::Result::STOPPED) {
        state_ = State::PowerPress;
        lastHeld_ = millis();
        return;
      }
      {
        RenderLock lock;
        const bool synced = result == clockSyncRun::Result::SYNCED;
        status_ = synced ? tr(STR_CLOCK_SYNC_OK) : tr(STR_CLOCK_SYNC_FAIL);
        if (synced && !loadSyncSplashPage(toBook_ ? APP_STATE.openEpubPath : std::string(), page_)) {
          LOG_ERR("SPL", "Splash page did not reload");
        }
      }
      requestUpdateAndWait();
      leave();
      return;
    }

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

void SyncSplashActivity::leave() {
  splashRun::ended();
  silentRestartKeepingScreen(toBook_);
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
