#if CROSSMX_READING_STATS
#include "PositionQuestion.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "readingstats/LocalStats.h"
#include "sync/WakeSync.h"

namespace readingstats {

namespace {
// Longer than the button debounce: a press made during a sync or a book load reaches the main loop only after it.
constexpr uint32_t QUIET_MS = 150;
}  // namespace

void QuietInput::restart() { lastHeld_ = millis(); }

bool QuietInput::isQuiet(const MappedInputManager& input) {
  using Button = MappedInputManager::Button;
  for (const Button button : {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down,
                              Button::PageBack, Button::PageForward}) {
    if (input.isPressed(button)) restart();
  }
  if (input.isPowerHeld()) restart();  // its release can count as Confirm
  int x = 0;
  int y = 0;
  if (input.isScreenTouchHeld(x, y)) restart();
  return millis() - lastHeld_ >= QUIET_MS;
}

void PositionQuestion::open(const GfxRenderer& renderer, const wakeSync::Continuation& continuation) {
  const localStats::Today today = localStats::today();
  // Without a known time "yesterday" could be wrong: the box shows the date of the other position then.
  const bool dayKnown = today.state == timeState::State::Trusted || today.state == timeState::State::Drifting;
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  shown_ = false;
  input_ = Input::NOT_SHOWN;
  box_.open(renderer, {safe.x, safe.y, safe.width, safe.height},
            {.here = continuation.localPercentage,
             .there = continuation.remote.percentage,
             .readAt = continuation.remote.timestamp,
             .today = dayKnown ? today.day : StatsMath::NO_DAY,
             .twelveHour = SETTINGS.clockFormat == 1});
}

void PositionQuestion::render(GfxRenderer& renderer, const MappedInputManager& input) const {
  if (!isOpen()) return;
  const auto labels = input.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  box_.render(renderer);
}

AskBox::Answer PositionQuestion::handleInput(const MappedInputManager& input, bool& redraw) {
  switch (input_) {
    case Input::NOT_SHOWN:
      if (shown_) {
        input_ = Input::SETTLING;
        quiet_.restart();
      }
      break;
    case Input::SETTLING:
      if (quiet_.isQuiet(input)) input_ = Input::OPEN;
      break;
    case Input::OPEN:
      return box_.handleInput(input, redraw);
  }
  return AskBox::Answer::NONE;
}

}  // namespace readingstats

#endif
