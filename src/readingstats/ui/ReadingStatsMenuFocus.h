#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

#include "ReadingStatsMenuRows.h"

namespace readingstats {

enum class HubKey : uint8_t { Previous, Next, Select, Back };

enum class HubAction : uint8_t {
  None,
  Focus,  // only the focus moves
  OpenRow,
  Sync,
  OpenSyncSettings,
  Leave,
  Cancel,
};

struct HubState {
  bool onIcon = false;  // the sync icon has the focus, not a row
  int row = 0;          // kept while the icon has the focus
  bool syncing = false;
  bool account = false;
};

struct HubPress {
  HubAction action = HubAction::None;
  bool onIcon = false;
  int row = 0;
};

// What selecting the sync icon does, by button or by touch.
constexpr HubAction hubIconAction(const HubState& state) {
  if (state.syncing) return HubAction::None;
  return state.account ? HubAction::Sync : HubAction::OpenSyncSettings;
}

// One key press on the hub. The icon sits before the first row: Previous from it goes to the last row, and Next from
// the last row goes to the first one.
constexpr HubPress pressHubKey(const HubState& state, const HubKey key) {
  if (state.syncing) return {key == HubKey::Back ? HubAction::Cancel : HubAction::None, state.onIcon, state.row};
  switch (key) {
    case HubKey::Previous:
      if (state.onIcon) return {HubAction::Focus, false, menuRowCount() - 1};
      if (state.row <= 0) return {HubAction::Focus, true, 0};
      return {HubAction::Focus, false, state.row - 1};
    case HubKey::Next:
      if (state.onIcon) return {HubAction::Focus, false, 0};
      return {HubAction::Focus, false, state.row + 1 < menuRowCount() ? state.row + 1 : 0};
    case HubKey::Select:
      if (state.onIcon) return {hubIconAction(state), true, state.row};
      return {menuRowOpens(menuRowAt(state.row)) ? HubAction::OpenRow : HubAction::None, false, state.row};
    case HubKey::Back:
      return {HubAction::Leave, state.onIcon, state.row};
  }
  return {HubAction::None, state.onIcon, state.row};
}

}  // namespace readingstats
#endif
