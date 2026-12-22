#pragma once
#if CROSSMX_READING_STATS

#include <cstdint>

#include "activities/Activity.h"
#include "readingstats/sync/SplashSync.h"
#include "readingstats/ui/AskBox.h"
#include "readingstats/ui/SyncSplashModel.h"

namespace readingstats {

// The "Syncing device" page of a power-button wake: splashSync::run() runs on the loop task behind it. A further
// position of another device moves the book or shows a question, with Wi-Fi off. The wake target then opens, on an X4
// through a silent restart that keeps the panel as it is, elsewhere directly. It is not a reader activity and opens no
// session.
class SyncSplashActivity final : public Activity {
 public:
  SyncSplashActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool toBook);

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class State : uint8_t { Paint, AwaitRelease, PowerPress, Question, Leaving, Left };

  void sync();
  bool inputQuiet();
  void leave();
  // Shows the result, then leave().
  void finish();
  void ask();
  void answer(bool continueThere);
  void enterPowerPress();

  const bool toBook_;
  State state_ = State::Paint;
  uint32_t startedAt_ = 0;
  uint32_t lastHeld_ = 0;
  bool firstPaint_ = true;
  SyncSplashModel page_;  // changed under the render lock
  splashSync::Result result_;
  AskBox question_;
  bool inputOpen_ = false;  // the question takes input once nothing was held for a moment
};

// Shows the page when this wake needs it (splashRun::start). False: the caller opens the wake target itself.
bool startSyncSplash(GfxRenderer& renderer, MappedInputManager& mappedInput, bool userWake, bool toBook);

}  // namespace readingstats

#endif
