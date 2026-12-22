#pragma once
#if CROSSMX_READING_STATS

#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "readingstats/SleepStats.h"
#include "readingstats/sync/SplashSync.h"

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
  // Shows `text` on the status line and waits for the paint. Nothing when it shows already.
  void showStatus(const char* text);
  bool inputQuiet();
  void leave();
  // The last status line, then leave().
  void finish(const char* text);
  void ask();
  void answer(bool continueThere);
  const char* movedLine();
  void enterPowerPress();

  const bool toBook_;
  State state_ = State::Paint;
  uint32_t startedAt_ = 0;
  uint32_t lastHeld_ = 0;
  bool firstPaint_ = true;
  const char* status_ = "";
  SleepStats::FullPage page_{};
  splashSync::Result result_;
  OptionPopup question_;
  bool continueChosen_ = false;
  bool inputOpen_ = false;  // the question takes input once nothing was held for a moment
  char movedLine_[64] = "";
};

// Shows the page when this wake needs it (splashRun::start). False: the caller opens the wake target itself.
bool startSyncSplash(GfxRenderer& renderer, MappedInputManager& mappedInput, bool userWake, bool toBook);

}  // namespace readingstats

#endif
