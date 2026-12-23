#include <gtest/gtest.h>

#include "ReadingStatsMenuFocus.h"

// Every key of the statistics hub in every state.

namespace {

using readingstats::HubAction;
using readingstats::hubIconAction;
using readingstats::HubKey;
using readingstats::HubState;
using readingstats::pressHubKey;

constexpr HubKey kKeys[] = {HubKey::Previous, HubKey::Next, HubKey::Select, HubKey::Back};

struct Expected {
  HubAction action;
  bool onIcon;
  int row;
};

// Rows: Timeline (no screen yet), Finished Books, Reading Rhythm.
TEST(HubFocus, EveryKeyInEveryIdleState) {
  const struct {
    HubState state;
    Expected previous, next, select, back;
  } kTable[] = {
      {{.onIcon = true, .row = 0, .account = true},
       {HubAction::Focus, false, 2},
       {HubAction::Focus, false, 0},
       {HubAction::Sync, true, 0},
       {HubAction::Leave, true, 0}},
      {{.onIcon = true, .row = 0, .account = false},
       {HubAction::Focus, false, 2},
       {HubAction::Focus, false, 0},
       {HubAction::OpenSyncSettings, true, 0},
       {HubAction::Leave, true, 0}},
      {{.row = 0, .account = true},
       {HubAction::Focus, true, 0},
       {HubAction::Focus, false, 1},
       {HubAction::None, false, 0},
       {HubAction::Leave, false, 0}},
      {{.row = 1, .account = true},
       {HubAction::Focus, false, 0},
       {HubAction::Focus, false, 2},
       {HubAction::OpenRow, false, 1},
       {HubAction::Leave, false, 1}},
      {{.row = 2, .account = false},
       {HubAction::Focus, false, 1},
       {HubAction::Focus, false, 0},
       {HubAction::OpenRow, false, 2},
       {HubAction::Leave, false, 2}},
  };
  for (const auto& line : kTable) {
    const Expected expected[] = {line.previous, line.next, line.select, line.back};
    for (int i = 0; i < 4; i++) {
      const auto result = pressHubKey(line.state, kKeys[i]);
      EXPECT_EQ(expected[i].action, result.action) << line.state.onIcon << line.state.row << " key " << i;
      EXPECT_EQ(expected[i].onIcon, result.onIcon) << line.state.onIcon << line.state.row << " key " << i;
      EXPECT_EQ(expected[i].row, result.row) << line.state.onIcon << line.state.row << " key " << i;
    }
  }
}

TEST(HubFocus, WhileSyncingOnlyBackActsAndTheFocusStays) {
  for (const bool onIcon : {true, false}) {
    for (int row = 0; row < 3; row++) {
      const HubState state{.onIcon = onIcon, .row = row, .syncing = true, .account = true};
      for (const HubKey key : kKeys) {
        const auto result = pressHubKey(state, key);
        EXPECT_EQ(key == HubKey::Back ? HubAction::Cancel : HubAction::None, result.action);
        EXPECT_EQ(onIcon, result.onIcon);
        EXPECT_EQ(row, result.row);
      }
    }
  }
}

TEST(HubFocus, ATapOnTheIconDoesWhatSelectDoes) {
  EXPECT_EQ(HubAction::Sync, hubIconAction({.account = true}));
  EXPECT_EQ(HubAction::OpenSyncSettings, hubIconAction({.account = false}));
  EXPECT_EQ(HubAction::None, hubIconAction({.syncing = true, .account = true}));
}

}  // namespace
