#if CROSSMX_READING_STATS
#include "ReadingStatsMenuHeader.h"

#include <FreeInkUIIcon.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "components/icons/listIcons.h"

namespace fui = freeink::ui;

namespace readingstats {

namespace {

constexpr uint8_t kFocusRadius = 8;
// Gaps of fui::header() (components/controls/header.h). Recheck on SDK bumps.
constexpr int kButtonGap = 8;
constexpr int kLabelGap = 6;
constexpr int kLeadingInset = 4;
constexpr int kLeadingGap = 6;

fui::StyleSet iconStyles(const bool focused) {
  if (!focused) return fui::plainStyles(fui::Paint::solid(fui::Color::Black));
  fui::StyleSet styles = fui::plainStyles(fui::Paint::solid(fui::Color::White));
  for (fui::BoxStyle* style : {&styles.normal, &styles.selected, &styles.focused, &styles.active, &styles.disabled}) {
    style->background = fui::Paint::solid(fui::Color::Black);
  }
  return styles;
}

}  // namespace

void setHubCorner(fui::HeaderProps& props, const fui::DrawTarget& target, const fui::Rect& band,
                  const HubCorner& corner, const fui::ActionId action, char (&label)[kHubCornerLabelBytes]) {
  props.trailingIcon = fui::bitmapFromIcon(corner.syncing ? icon_wifi_32 : icon_refresh_cw_32);
  props.trailingAction = action;
  props.trailingEnabled = !corner.syncing;
  props.trailingStyles = iconStyles(corner.focused);
  props.trailingRadius = kFocusRadius;

  // A centered title leaves no room for the text on a 480 px screen.
  props.titleText.align = fui::TextAlign::Left;
  int left = props.sidePadding;
  if (props.leadingIcon) {
    left = std::max(left, kLeadingInset + (props.leadingSize + props.leadingIcon.width) / 2 + kLeadingGap);
  }
  const int room = band.width - left - props.sidePadding - props.trailingSize - kButtonGap - kLabelGap -
                   target.measureText(props.titleText.font, props.title, props.titleText).width;
  const auto fits = [&](const char* text) {
    return target.measureText(props.subtitleText.font, text, props.subtitleText).width <= room;
  };

  props.rightLabel = nullptr;
  if (corner.syncing) {
    snprintf(label, sizeof(label), "%s", tr(STR_RS_SYNCING));
    if (fits(label)) props.rightLabel = label;
    return;
  }
  if (corner.syncedTime[0] == '\0') return;
  snprintf(label, sizeof(label), tr(STR_RS_SYNCED), corner.syncedTime);
  if (!fits(label)) snprintf(label, sizeof(label), "%s", corner.syncedTime);
  if (fits(label)) props.rightLabel = label;
}

}  // namespace readingstats
#endif
