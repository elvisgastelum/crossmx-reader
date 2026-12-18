#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <memory>

#include "BarChart.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"
#include "readingstats/DateFormat.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMath.h"

namespace readingstats {

// Text and chart the view points at but does not copy. The screen owns it.
struct ThisDeviceContent {
  uint32_t minutes[StatsMath::RECENT_DAYS] = {};
  const char* labels[StatsMath::RECENT_DAYS] = {};
  BarChartData chart;
  // "Reading Since" date. A long date is wider than the value column in portrait
  // ("30 de septiembre de 2025" is about 300 px), so it is a note under its row.
  char since[PagedStatsView::kLabelBytes] = {};
};

constexpr uint16_t kThisDeviceChartHeight = 150;
// Monday first, as StatsMath::weekday() counts. Every key is named here so the
// i18n strip keeps it.
constexpr StrId kThisDeviceWeekdays[7] = {StrId::STR_RS_WEEKDAY_1, StrId::STR_RS_WEEKDAY_2, StrId::STR_RS_WEEKDAY_3,
                                          StrId::STR_RS_WEEKDAY_4, StrId::STR_RS_WEEKDAY_5, StrId::STR_RS_WEEKDAY_6,
                                          StrId::STR_RS_WEEKDAY_7};

// Fills a PagedStatsView (or a test double with the same add calls) with the
// This Device figures from the stats cache. Rows that need today's date
// (Today, 7-Day Avg, Reading Streak and the Last 7 Days chart) appear only when
// the board has a clock chip and the clock reads a date.
// hasClockChip: halClock.isAvailable(). today: StatsMath::localDay() of now, or
// NO_DAY. Formats every text here, once, so a repaint never formats or allocates.
template <typename View>
void fillThisDevice(View& view, const StatsCache::Summary& summary, const bool hasClockChip, const int32_t today,
                    ThisDeviceContent& content) {
  const StatsMath::Totals totals = summary.totals();
  if (totals.sessions == 0) {
    view.setStateMessage(tr(STR_RS_NO_SESSIONS));
    return;
  }

  char value[PagedStatsView::kValueBytes];
  const auto duration = [&value](const uint64_t seconds) -> const char* {
    DateFormat::formatDuration(value, sizeof(value),
                               seconds > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(seconds));
    return value;
  };
  const auto number = [&value](const uint32_t n) -> const char* {
    snprintf(value, sizeof(value), "%" PRIu32, n);
    return value;
  };

  StatsMath::ScreenDays days;
  const bool dated = summary.screenDays(hasClockChip, today, days);
  if (dated) {
    view.addRow(tr(STR_RS_TODAY), duration(days.todaySeconds));
    view.addRow(tr(STR_RS_AVG_7_DAY), duration(days.sevenDayAvgSeconds));
    snprintf(value, sizeof(value), tr(STR_RS_DAYS), static_cast<unsigned>(days.currentStreak));
    view.addRow(tr(STR_RS_READING_STREAK), value);
  }
  view.addRow(tr(STR_RS_TOTAL_TIME), duration(totals.seconds));
  // A clock chip that has no date yet, or older sessions logged without one.
  if (hasClockChip ? today == StatsMath::NO_DAY : totals.undatedSessions > 0) {
    view.addNote(tr(STR_RS_CLOCK_NOT_SET));
  }

  if (dated) {
    for (size_t i = 0; i < StatsMath::RECENT_DAYS; i++) {
      content.minutes[i] = days.lastDaysSeconds[i] / 60;
      const int32_t day = today - static_cast<int32_t>(StatsMath::RECENT_DAYS - 1 - i);
      content.labels[i] = I18n::getInstance().get(kThisDeviceWeekdays[StatsMath::weekday(day)]);
    }
    content.chart = BarChartData{content.minutes, content.labels, static_cast<uint8_t>(StatsMath::RECENT_DAYS),
                                 static_cast<int8_t>(StatsMath::RECENT_DAYS - 1), true};
    char heading[PagedStatsView::kLabelBytes];
    snprintf(heading, sizeof(heading), "%s \xc2\xb7 %s", tr(STR_RS_LAST_7_DAYS), tr(STR_RS_MINUTES));
    view.addHeading(heading);
    view.addChart(&content.chart, kThisDeviceChartHeight);
  }

  view.addRow(tr(STR_RS_SESSIONS), number(totals.sessions));
  view.addRow(tr(STR_RS_AVG_SESSION), duration(totals.avgSessionSeconds));
  view.addRow(tr(STR_RS_LONGEST_SESSION), duration(totals.longestSessionSeconds));
  // Page counts exist only for sessions read since the page sidecar shipped.
  const bool paged = summary.pagedSeconds > 0;
  view.addRow(tr(STR_RS_PAGES_TURNED), paged ? number(totals.pages) : "--");
  if (paged) {
    snprintf(value, sizeof(value), "%" PRIu32 ".%" PRIu32, totals.pagesPerMinuteTenths / 10,
             totals.pagesPerMinuteTenths % 10);
  }
  view.addRow(tr(STR_RS_PAGES_PER_MIN), paged ? value : "--");
  view.addRow(tr(STR_RS_BOOKS_FINISHED), number(totals.booksFinished));

  content.since[0] = '\0';
  if (totals.firstDay != StatsMath::NO_DAY) {
    // Day 0 is 2000-01-01; gmtime_r turns the day back into a calendar date.
    const time_t midnight =
        static_cast<time_t>(SessionLogReader::MIN_DATED_START + static_cast<int64_t>(totals.firstDay) * 86400);
    struct tm date = {};
    if (gmtime_r(&midnight, &date) == nullptr ||
        !DateFormat::formatLongDate(content.since, sizeof(content.since), static_cast<uint16_t>(date.tm_year + 1900),
                                    static_cast<uint8_t>(date.tm_mon + 1), static_cast<uint8_t>(date.tm_mday))) {
      content.since[0] = '\0';
    }
  }
  if (content.since[0] != '\0') {
    view.addRow(tr(STR_RS_READING_SINCE), "");
    view.addNote(content.since);
  } else {
    view.addRow(tr(STR_RS_READING_SINCE), "--");
  }
}

}  // namespace readingstats

// Reading stats for this device: totals on every board, day figures and the
// Last 7 Days chart only with a set clock.
class ThisDeviceActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  ThisDeviceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsThisDevice", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  readingstats::PagedStatsView view;
  readingstats::ThisDeviceContent content;
};
#endif
