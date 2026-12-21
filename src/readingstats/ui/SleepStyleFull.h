#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include <cstdio>
#include <functional>
#include <string>

#include "readingstats/DateFormat.h"
#include "readingstats/SleepStats.h"
#include "readingstats/StatsMath.h"

class GfxRenderer;

namespace readingstats {

// Draws the Full stats sleep page into the framebuffer in portrait; the caller
// shows it. cleanScreen runs once the stats are read, before drawing: it shows
// a white screen so the previous page does not ghost through. False, before
// cleanScreen and with the framebuffer as it was, when the stats cannot be read
// or memory is short: the caller then draws the upstream sleep screen.
bool drawSleepStyleFull(GfxRenderer& renderer, const std::function<void()>& cleanScreen);

#if FREEINK_DEVICE_X4
// Loads the page of the wake splash. bookPath: the book about to open; empty when waking to Home. False, with
// page as it was, when the stats cannot be read or memory is short.
bool loadSyncSplashPage(const std::string& bookPath, SleepStats::FullPage& page);

// Draws it into the framebuffer: no cover, no heat map, no "Sleeping"; at the bottom the sync icon and statusLine.
void drawSyncSplashPage(GfxRenderer& renderer, const SleepStats::FullPage& page, const char* statusLine);
#endif

// fillFullPage() gives the figures of this device; this puts the StatsSource
// ones (all devices when cached) into a dated page, with the same formatting.
// An undated page is left as it is.
inline void applySleepDays(const StatsMath::ScreenDays& days, SleepStats::FullPage& page) {
  if (!page.dated) return;
  using SleepStats::FullPage;
  if (!DateFormat::formatDuration(page.todayValue, sizeof(page.todayValue), days.todaySeconds)) {
    page.todayValue[0] = '\0';
  }
  char streak[FullPage::kTextBytes];
  snprintf(streak, sizeof(streak), tr(STR_RS_DAY_STREAK), static_cast<unsigned>(days.currentStreak));
  snprintf(page.streakLine, sizeof(page.streakLine), "%s \xc2\xb7 %s", tr(STR_RS_OF_READING), streak);
  if (!DateFormat::formatDuration(page.boxes[0].value, FullPage::kValueBytes, days.sevenDayAvgSeconds)) {
    page.boxes[0].value[0] = '\0';
  }
  if (!DateFormat::formatDuration(page.boxes[1].value, FullPage::kValueBytes, days.thisWeekSeconds)) {
    page.boxes[1].value[0] = '\0';
  }
}

}  // namespace readingstats
#endif
