#pragma once
#if CROSSMX_READING_STATS

#if FREEINK_DEVICE_X4

#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "readingstats/SleepStats.h"
#include "sync/WakeSync.h"

namespace readingstats {

// The "Syncing device" page of a power-button wake: the clock sync runs on the loop task behind it, then, when the
// wake goes to a book with a sync server set up, the same Wi-Fi session syncs that book (progress, then reading
// data). A further position of another device moves the book or shows a question, with Wi-Fi off. The wake target then
// opens through a silent restart that keeps the panel as it is. It is not a reader
// activity and opens no session.
class SyncSplashActivity final : public Activity {
 public:
  SyncSplashActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool toBook);

  void onEnter() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;

  // Shows `text` on the status line and waits for the paint. Loop task only.
  void showStatus(const char* text);

 private:
  enum class State : uint8_t { Paint, AwaitRelease, PowerPress, Question };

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
  wakeSync::Continuation continuation_;
  OptionPopup question_;
  bool continueChosen_ = false;
  bool inputOpen_ = false;  // the question takes input once Confirm and Back were up for a moment
  char movedLine_[64] = "";
};

// Shows the page when this wake needs it (splashRun::start). Only on a confirmed X4. False: the caller opens the wake
// target itself.
bool startSyncSplash(GfxRenderer& renderer, MappedInputManager& mappedInput, bool userWake, bool toBook);

}  // namespace readingstats

#else

class GfxRenderer;
class MappedInputManager;

namespace readingstats {
// The page ends with a restart, which these boards must not do, so they open the wake target directly.
inline bool startSyncSplash(GfxRenderer&, MappedInputManager&, bool, bool) { return false; }
}  // namespace readingstats

#endif

#endif
