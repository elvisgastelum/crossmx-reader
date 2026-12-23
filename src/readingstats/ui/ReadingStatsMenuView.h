#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

#include "ReadingStatsMenuRows.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsMath.h"
#include "readingstats/StatsSource.h"
#include "readingstats/sync/StatsParsers.h"
#include "readingstats/sync/StatsPull.h"

class GfxRenderer;

// Text, layout and drawing of the statistics hub above and beside its row list. No SD card, clock or
// heap access, so the host tests draw it with a recording renderer.
namespace readingstats {

// Books finished on any reader. Not known when the book cache cannot be read.
struct FinishedTotals {
  bool known = false;
  uint32_t total = 0;
  uint32_t thisYear = 0;
};

// What load() read, for fillHubFigures().
struct HubData {
  const StatsSource::View& view;
  localStats::Today now;
  StatsPull::State sync = StatsPull::State::OK;
  FinishedTotals finished;
  const char* yesterdayTitle = nullptr;  // the first book read yesterday; "" without a title, nullptr when none
  uint32_t syncedAt = 0;                 // the last successful sync; 0 when none
  bool twelveHour = false;
};

// The hub's figures and texts, about 0.8 KB: allocate it. Pointers are tr() texts.
struct HubFigures {
  static constexpr int kBoxes = 3;
  struct Box {
    char value[24];
    const char* label;
  };
  Box boxes[kBoxes];
  uint8_t calendar[StatsMath::CALENDAR_DAYS];
  uint32_t calendarSeconds[StatsMath::CALENDAR_DAYS];
  int32_t today;         // NO_DAY without day figures
  const char* message;   // shown in place of the heat map; nullptr when there is a map
  const char* dateNote;  // the date is an estimate; nullptr when it is not
  const char* syncNote;  // the last sync needs attention; nullptr when it does not
  char allTime[96];
  char timeline[statsParsers::BOOK_TITLE_SIZE + 32];  // row subtitles; empty when there is nothing to say
  char finished[96];
  const char* rhythm;   // nullptr while no session has a date
  char syncedTime[12];  // local time of the last successful sync, "14:18" or "2:18 PM"; "" when none
};

void fillHubFigures(HubFigures& out, const HubData& data);
// Subtitle of a row, or nullptr.
const char* hubSubtitle(const HubFigures& figures, MenuRow row);

struct HubBox {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};

// The room between the header and the button hints, and the list geometry of the theme.
struct HubSpace {
  HubBox body;
  bool wide = false;     // landscape: two columns
  int sidePadding = 0;   // beside the figures
  int minRowHeight = 0;  // of a list row with a subtitle
  int rowTextInset = 0;  // from both edges of the list to the row text together
};

// HubSpace::rowTextInset from the theme's list metrics: the SDK list also keeps the scroll bar and 2 px
// clear when the row inset is narrower than that.
constexpr int hubRowTextInset(const int listInset, const int listSidePadding, const int listScrollWidth) {
  const int scrollStrip = listScrollWidth > 0 ? listScrollWidth + 2 - listInset : 0;
  return 2 * (listInset + listSidePadding) + (scrollStrip > 0 ? scrollStrip : 0);
}

constexpr int kHubRowGap = 6;
constexpr int kHubSubtitleLines = 2;  // a longer row subtitle is shortened

struct HubLayout {
  HubBox boxes;
  HubBox map;   // notes, heat map and the all-time line
  HubBox rows;  // exactly high enough for the three rows, wrapped subtitles included
  int rowHeight = 0;
};

// Portrait: boxes, map, rows from top to bottom. Landscape: map on the left; boxes and rows on the right.
// figures: nullptr while they load.
HubLayout layoutHub(const GfxRenderer& renderer, const HubSpace& space, const HubFigures* figures);

// Draws everything but the header, the rows and the button hints. Without figures only message shows.
// No allocation: it runs on every selection move.
void drawHub(const GfxRenderer& renderer, const HubLayout& layout, const HubFigures* figures, const char* message);

}  // namespace readingstats
#endif
