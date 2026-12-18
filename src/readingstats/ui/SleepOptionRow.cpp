#if CROSSMX_READING_STATS
#include "SleepOptionRow.h"

#include <I18n.h>
#include <Logging.h>

#include "MappedInputManager.h"

namespace readingstats {

namespace {

// Off and Full. Cover + band is offered once its page exists; until then the
// popup note would be wrong for it.
constexpr uint8_t kOfferedStyles = 2;

}  // namespace

const char* SleepOptionRow::label() const { return tr(STR_RS_SLEEP_ROW); }

void SleepOptionRow::activate() {
  const char* options[kOfferedStyles];
  for (uint8_t i = 0; i < kOfferedStyles; i++) options[i] = SleepStats::styleName(static_cast<SleepStats::Style>(i));
  const uint8_t current = style;
  popup.show(tr(STR_RS_SLEEP_ROW), tr(STR_RS_SLEEP_OVERRIDES_NOTE), options, kOfferedStyles,
             current < kOfferedStyles ? current : 0, [this](const int chosen) {
               if (chosen == style) return;
               if (SleepStats::save(static_cast<SleepStats::Style>(chosen))) {
                 style = static_cast<uint8_t>(chosen);
               } else {
                 LOG_ERR("RSSLP", "Sleep option not saved");
               }
             });
  dirty = true;
}

bool SleepOptionRow::handleInput(MappedInputManager& input) {
  if (!popup.isActive()) return false;
  popup.handleInput(input, [this] { dirty = true; });
  if (dirty) return true;
  // Held or pressed buttons and touches stay with the popup, so the list under
  // it never pages or selects on them.
  using Button = MappedInputManager::Button;
  for (const Button button : {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down}) {
    if (input.isPressed(button) || input.wasReleased(button)) return true;
  }
  int x = 0, y = 0;
  return input.isScreenTouchHeld(x, y) || input.wasScreenTouchPressed(x, y) || input.wasScreenTouchReleased();
}

bool SleepOptionRow::render(GfxRenderer& renderer, MappedInputManager& input) {
  if (!popup.isActive()) return false;
  // Drawn over the menu frame still in the framebuffer; the menu redraws on close.
  if (dirty.exchange(false)) popup.processRender(renderer, input);
  return true;
}

}  // namespace readingstats
#endif
