#pragma once

#if CROSSMX_READING_STATS
#include <components/controls/header.h>

#include <cstddef>

namespace readingstats {

// The sync icon in the corner of the hub header and the text beside it.
struct HubCorner {
  const char* syncedTime = "";  // of the last successful sync; "" when there was none
  bool focused = false;
  bool syncing = false;
};

constexpr size_t kHubCornerLabelBytes = 48;

// Adds the corner to the header props, whose title, text styles, side padding and button sizes are set. The title is
// left-aligned in every theme. The text is "Synced 14:18"; the time alone, or nothing, when the title would not fit
// beside it. `label` must live until fui::header() returns. While syncing the icon takes no tap.
void setHubCorner(freeink::ui::HeaderProps& props, const freeink::ui::DrawTarget& target, const freeink::ui::Rect& band,
                  const HubCorner& corner, freeink::ui::ActionId action, char (&label)[kHubCornerLabelBytes]);

}  // namespace readingstats
#endif
