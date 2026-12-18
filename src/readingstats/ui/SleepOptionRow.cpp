#if CROSSMX_READING_STATS
#include "SleepOptionRow.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>

#include <string>
#include <vector>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace readingstats {

namespace {

constexpr int kMargin = 20;   // popup inset from the screen sides
constexpr int kPadding = 16;  // text inset inside the popup
constexpr int kRowGap = 6;
constexpr int kNoteLines = 3;

}  // namespace

const char* SleepOptionRow::label() const { return tr(STR_RS_SLEEP_ROW); }

void SleepOptionRow::activate() {
  cursor = style.load();
  opened = true;
  open = true;
}

bool SleepOptionRow::handleInput(MappedInputManager& input) {
  if (!open) return false;
  using Button = MappedInputManager::Button;
  if (input.wasReleased(Button::Back)) {
    open = false;
  } else if (input.wasReleased(Button::Confirm)) {
    const uint8_t chosen = cursor;
    if (chosen != style) {
      if (SleepStats::save(static_cast<SleepStats::Style>(chosen))) {
        style = chosen;
      } else {
        LOG_ERR("RSSLP", "Sleep option not saved");
      }
    }
    open = false;
  } else if (input.wasReleased(Button::Up) || input.wasReleased(Button::Left)) {
    cursor = static_cast<uint8_t>((cursor + SleepStats::STYLE_COUNT - 1) % SleepStats::STYLE_COUNT);
  } else if (input.wasReleased(Button::Down) || input.wasReleased(Button::Right)) {
    cursor = static_cast<uint8_t>((cursor + 1) % SleepStats::STYLE_COUNT);
  } else {
    // Presses and taps stay with the popup, so the list under it never acts on them.
    bool pressed = false;
    for (const Button button : {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down}) {
      pressed = pressed || input.wasPressed(button);
    }
    int x = 0, y = 0;
    return pressed || input.wasScreenTouchPressed(x, y) || input.wasScreenTapped(x, y) ||
           input.wasScreenTouchReleased();
  }
  return true;
}

bool SleepOptionRow::render(GfxRenderer& renderer, MappedInputManager& input) {
  if (!open) {
    drawnCursor = kNotDrawn;
    return false;
  }
  const uint8_t highlighted = cursor;
  if (!opened.exchange(false) && drawnCursor == highlighted) return true;
  drawnCursor = highlighted;
  const int width = renderer.getScreenWidth() - 2 * kMargin;
  const int textWidth = width - 2 * kPadding;
  const int titleLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int rowHeight = titleLine + 2 * kRowGap;
  const int noteLine = renderer.getLineHeight(UI_10_FONT_ID);
  const std::vector<std::string> note =
      renderer.wrappedText(UI_10_FONT_ID, tr(STR_RS_SLEEP_OVERRIDES_NOTE), textWidth, kNoteLines);
  const int height = kPadding + titleLine + kRowGap + SleepStats::STYLE_COUNT * rowHeight + kRowGap +
                     static_cast<int>(note.size()) * noteLine + kPadding;
  const int x = kMargin;
  int y = (renderer.getScreenHeight() - height) / 2;

  // Drawn over the menu frame still in the framebuffer; the menu redraws on close.
  renderer.fillRect(x - 2, y - 2, width + 4, height + 4, false);
  renderer.drawRect(x, y, width, height, 2, true);
  y += kPadding;
  renderer.drawText(UI_12_FONT_ID, x + kPadding, y, tr(STR_RS_SLEEP_ROW), true, EpdFontFamily::BOLD);
  y += titleLine + kRowGap;
  for (uint8_t i = 0; i < SleepStats::STYLE_COUNT; i++, y += rowHeight) {
    const bool selected = i == highlighted;
    if (selected) renderer.fillRect(x + kPadding / 2, y, width - kPadding, rowHeight, true);
    renderer.drawText(UI_12_FONT_ID, x + kPadding, y + kRowGap,
                      SleepStats::styleName(static_cast<SleepStats::Style>(i)), !selected);
  }
  y += kRowGap;
  for (const std::string& line : note) {
    renderer.drawText(UI_10_FONT_ID, x + kPadding, y, line.c_str());
    y += noteLine;
  }

  const auto labels = input.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  return true;
}

}  // namespace readingstats
#endif
