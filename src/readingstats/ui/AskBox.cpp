#if CROSSMX_READING_STATS
#include "AskBox.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>

#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "PositionText.h"
#include "WrapText.h"
#include "fontIds.h"
#include "readingstats/DateFormat.h"
#include "readingstats/SessionLogReader.h"
#include "readingstats/StatsMath.h"

namespace readingstats {

namespace {
constexpr int BOX_MAX_WIDTH = 420;
constexpr int SIDE_GAP = 20;
constexpr int PADDING = 18;
constexpr int OPTION_PADDING = 12;
constexpr int OPTION_GAP = 12;
constexpr int TITLE_GAP = 16;
constexpr int NOTE_GAP = 4;
constexpr int FRAME = 2;
constexpr int SELECTED_FRAME = 3;
constexpr int RADIUS = 8;

static_assert(StatsMath::NO_DAY == -1, "the default of AskBox::Question::today");

// "Last read yesterday, 22:14", or the date when the day is another one or today is not known.
void lastReadText(char* out, const size_t size, const AskBox::Question& question) {
  out[0] = '\0';
  if (question.readAt < SessionLogReader::MIN_DATED_START) return;
  const time_t at = static_cast<time_t>(question.readAt);
  struct tm local = {};
  if (localtime_r(&at, &local) == nullptr) return;
  const int32_t day = StatsMath::today(question.readAt);
  const bool isToday = question.today != StatsMath::NO_DAY && day == question.today;
  const bool isYesterday = question.today != StatsMath::NO_DAY && day == question.today - 1;
  if (!isToday && !isYesterday) {
    char date[64];
    if (DateFormat::formatLongDate(date, sizeof(date), static_cast<uint16_t>(local.tm_year + 1900),
                                   static_cast<uint8_t>(local.tm_mon + 1), static_cast<uint8_t>(local.tm_mday))) {
      snprintf(out, size, tr(STR_RS_LAST_READ), date);
    }
    return;
  }
  char hour[12];
  if (question.twelveHour) {
    const int hour12 = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
    snprintf(hour, sizeof(hour), "%d:%02d %s", hour12, local.tm_min,
             local.tm_hour >= 12 ? tr(STR_RS_CLOCK_PM) : tr(STR_RS_CLOCK_AM));
  } else {
    snprintf(hour, sizeof(hour), "%02d:%02d", local.tm_hour, local.tm_min);
  }
  snprintf(out, size, isToday ? tr(STR_RS_LAST_READ_TODAY) : tr(STR_RS_LAST_READ_YESTERDAY), hour);
}
}  // namespace

int AskBox::layoutOption(const GfxRenderer& renderer, const Option& option, const bool draw) {
  const int x = option.area.x + OPTION_PADDING;
  const int width = option.area.width - 2 * OPTION_PADDING;
  int y = option.area.y + OPTION_PADDING;
  y += wrapText(renderer, UI_12_FONT_ID, option.label, x, y, width, true, draw) * renderer.getLineHeight(UI_12_FONT_ID);
  if (option.note[0] != '\0') {
    y += NOTE_GAP;
    y +=
        wrapText(renderer, UI_10_FONT_ID, option.note, x, y, width, true, draw) * renderer.getLineHeight(UI_10_FONT_ID);
  }
  return y + OPTION_PADDING - option.area.y;
}

void AskBox::open(const GfxRenderer& renderer, const Area& area, const Question& question) {
  const PositionText positions(question.here, question.there);
  snprintf(options_[0].label, sizeof(options_[0].label), tr(STR_RS_CONTINUE_AT), positions.to);
  lastReadText(options_[0].note, sizeof(options_[0].note), question);
  snprintf(options_[1].label, sizeof(options_[1].label), tr(STR_RS_STAY_AT), positions.from);
  snprintf(options_[1].note, sizeof(options_[1].note), "%s", tr(STR_RS_WHERE_YOU_LEFT_IT));

  box_.width = std::min(BOX_MAX_WIDTH, area.width - 2 * SIDE_GAP);
  box_.x = area.x + (area.width - box_.width) / 2;
  int height = PADDING + renderer.getLineHeight(UI_12_FONT_ID) + TITLE_GAP;
  for (Option& option : options_) {
    option.area = {box_.x + PADDING, height, box_.width - 2 * PADDING, 0};  // y from the top of the box
    option.area.height = layoutOption(renderer, option, false);
    height += option.area.height + OPTION_GAP;
  }
  box_.height = height - OPTION_GAP + PADDING;
  box_.y = area.y + (area.height - box_.height) / 2;
  for (Option& option : options_) option.area.y += box_.y;
  selected_ = 0;
  open_ = true;
}

AskBox::Answer AskBox::handleInput(const MappedInputManager& input, bool& redraw) {
  if (!open_) return Answer::NONE;
  const auto answerOf = [](const int option) { return option == 0 ? Answer::CONTINUE : Answer::STAY; };
  int x = 0;
  int y = 0;
  if (input.wasScreenTapped(x, y)) {
    for (int i = 0; i < OPTIONS; i++) {
      if (!options_[i].area.contains(x, y)) continue;
      haptic_feedback::touchAction();
      return answerOf(i);
    }
    if (box_.contains(x, y)) return Answer::NONE;
    haptic_feedback::touchAction();
    return Answer::STAY;
  }
  if (input.wasScreenTouchDown(x, y)) {
    for (int i = 0; i < OPTIONS; i++) {
      if (!options_[i].area.contains(x, y) || selected_ == i) continue;
      selected_ = static_cast<uint8_t>(i);
      redraw = true;
    }
    return Answer::NONE;
  }
  using Button = MappedInputManager::Button;
  if (input.wasPressed(Button::NavPrevious) || input.wasPressed(Button::NavNext)) {
    selected_ = static_cast<uint8_t>(1 - selected_);
    redraw = true;
    return Answer::NONE;
  }
  if (input.wasReleased(Button::Confirm)) return answerOf(selected_);
  if (input.wasReleased(Button::Back)) return Answer::STAY;
  return Answer::NONE;
}

void AskBox::render(const GfxRenderer& renderer) const {
  if (!open_) return;
  renderer.fillRoundedRect(box_.x, box_.y, box_.width, box_.height, RADIUS, Color::White);
  renderer.drawRoundedRect(box_.x, box_.y, box_.width, box_.height, FRAME, RADIUS, true);
  const std::string title =
      renderer.truncatedText(UI_12_FONT_ID, tr(STR_RS_READ_FURTHER), box_.width - 2 * PADDING, EpdFontFamily::BOLD);
  const int titleWidth = renderer.getTextWidth(UI_12_FONT_ID, title.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, box_.x + (box_.width - titleWidth) / 2, box_.y + PADDING, title.c_str(), true,
                    EpdFontFamily::BOLD);
  const int selected = selected_;
  for (int i = 0; i < OPTIONS; i++) {
    const Area& area = options_[i].area;
    if (i == selected) renderer.fillRoundedRect(area.x, area.y, area.width, area.height, RADIUS, Color::LightGray);
    renderer.drawRoundedRect(area.x, area.y, area.width, area.height, i == selected ? SELECTED_FRAME : 1, RADIUS, true);
    layoutOption(renderer, options_[i], true);
  }
}

}  // namespace readingstats
#endif
