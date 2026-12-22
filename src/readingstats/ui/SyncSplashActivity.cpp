#if CROSSMX_READING_STATS
#include "SyncSplashActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <string>
#include <utility>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "SilentRestart.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsMath.h"
#include "readingstats/power/SplashRun.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/ui/SyncSplashView.h"
#include "util/PowerButtonClickInput.h"

namespace readingstats {

namespace {
// Longer than the button debounce: a press made during the sync reaches the main loop only after it.
constexpr uint32_t QUIET_MS = 150;

bool powerPressed(void*) { return gpio.isPowerButtonPhysicallyPressed(); }

// Its title, or its file name.
std::string bookTitle(const std::string& path) {
  for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
    if (book.path == path && !book.title.empty()) return book.title;
  }
  return path.substr(path.find_last_of('/') + 1);
}
}  // namespace

SyncSplashActivity::SyncSplashActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool toBook)
    : Activity("SyncSplash", renderer, mappedInput), toBook_(toBook) {}

void SyncSplashActivity::onEnter() {
  Activity::onEnter();
  startedAt_ = millis();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  const std::string& book = APP_STATE.openEpubPath;
  page_.start(toBook_, splashSync::syncsBook(book), bookTitle(book).c_str());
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
  // No answer until the device sleeps means "Stay".
  if (state_ == State::Question) {
    wakeSync::stayHere(result_.continuation);
    result_.continuation.kind = wakeSync::Continuation::Kind::NONE;
  }
  splashRun::ended();
}

void SyncSplashActivity::render(RenderLock&&) {
  drawSyncSplash(renderer, page_);
  if (question_.isOpen()) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    question_.render(renderer);
  }
  // The first paint replaces the sleep picture; later ones change little.
  renderer.displayBuffer(firstPaint_ ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  firstPaint_ = false;
  // The sync needs the heap that the decompressed fonts hold.
  if (FontCacheManager* fonts = renderer.getFontCacheManager()) fonts->clearCache();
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

    case State::Question: {
      if (!inputOpen_) {
        inputOpen_ = inputQuiet();
        return;
      }
      bool redraw = false;
      const AskBox::Answer chosen = question_.handleInput(mappedInput, redraw);
      if (chosen != AskBox::Answer::NONE) {
        answer(chosen == AskBox::Answer::CONTINUE);
      } else if (redraw) {
        requestUpdate();
      }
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
  splashSync::run({.renderer = renderer,
                   .bookPath = APP_STATE.openEpubPath,
                   .toBook = toBook_,
                   .startedAt = startedAt_,
                   .board = clockPolicy::board(),
                   .stop = powerPressed,
                   .onStep =
                       [](void* context, const syncProcess::StepId step, const splashSync::Result& result) {
                         auto& self = *static_cast<SyncSplashActivity*>(context);
                         {
                           RenderLock lock;
                           if (!self.page_.stepChanged(step, result, WiFi.status() == WL_CONNECTED)) return;
                         }
                         self.requestUpdateAndWait();
                       },
                   .context = this},
                  result_);
  using Kind = wakeSync::Continuation::Kind;
  const bool stopped = result_.report.outcome == syncProcess::Outcome::STOPPED;
  const bool moved = result_.continuation.kind == Kind::MOVED;
  if (moved) {
    RenderLock lock;
    page_.moved(result_.continuation);
  }
  if (stopped) {
    if (moved) {
      {
        RenderLock lock;
        page_.hold(result_.report);
      }
      requestUpdateAndWait();
    }
    enterPowerPress();
    return;
  }
  if (result_.continuation.kind == Kind::ASK) {
    ask();
    return;
  }
  finish();
}

// A press or touch made during the sync must not reach the question or the wake target.
bool SyncSplashActivity::inputQuiet() {
  using Button = MappedInputManager::Button;
  for (const Button button : {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down,
                              Button::PageBack, Button::PageForward}) {
    if (mappedInput.isPressed(button)) lastHeld_ = millis();
  }
  if (mappedInput.isPowerHeld()) lastHeld_ = millis();  // its release can count as Confirm
  int x = 0;
  int y = 0;
  if (mappedInput.isScreenTouchHeld(x, y)) lastHeld_ = millis();
  return millis() - lastHeld_ >= QUIET_MS;
}

void SyncSplashActivity::enterPowerPress() {
  state_ = State::PowerPress;
  lastHeld_ = millis();
}

void SyncSplashActivity::finish() {
  {
    RenderLock lock;
    page_.finish(result_.report);
  }
  requestUpdateAndWait();
  if (result_.end == splashSync::End::RESTART_KEEPING_SCREEN) {
    leave();  // setup() absorbs held buttons
    return;
  }
  state_ = State::Leaving;
  lastHeld_ = millis();
}

void SyncSplashActivity::ask() {
  const localStats::Today today = localStats::today();
  // Without a known time "yesterday" could be wrong: the box shows the date of the other position then.
  const bool dayKnown = today.state == timeState::State::Trusted || today.state == timeState::State::Drifting;
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  {
    RenderLock lock;
    page_.hold(result_.report);
    question_.open(renderer, {safe.x, safe.y, safe.width, safe.height},
                   {.here = result_.continuation.localPercentage,
                    .there = result_.continuation.remote.percentage,
                    .readAt = result_.continuation.remote.timestamp,
                    .today = dayKnown ? today.day : StatsMath::NO_DAY,
                    .twelveHour = SETTINGS.clockFormat == 1});
  }
  state_ = State::Question;
  requestUpdateAndWait();
  lastHeld_ = millis();
}

void SyncSplashActivity::answer(const bool continueThere) {
  bool moved = false;
  if (continueThere) {
    moved = wakeSync::continueThere(APP_STATE.openEpubPath, result_.continuation);
  } else {
    wakeSync::stayHere(result_.continuation);
  }
  {
    RenderLock lock;
    question_.close();
    if (moved) {
      page_.moved(result_.continuation);
    } else if (continueThere) {
      page_.moveFailed();
    }
  }
  result_.continuation.kind = wakeSync::Continuation::Kind::NONE;  // answered
  finish();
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
