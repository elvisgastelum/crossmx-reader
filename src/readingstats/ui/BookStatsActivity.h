#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>
#include <memory>

#include "BookStatsModel.h"
#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"
#include "readingstats/time/TimeState.h"

// Stats for one finished book across all readers, opened from Finished Books.
// Reads the book's cache record and its server data once in onEnter, merged by
// the same rule as the list (StatsMerge); the list already ran StatsCache::update().
class BookStatsActivity final : public Activity {
 public:
  // bookIndex: StatsCache::readBook index, or StatsMerge::SERVER_ROW | the
  // ServerBooks index of a book only the server knows. nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput, uint32_t bookIndex);

  BookStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const uint32_t bookIndex)
      : Activity("RsBookStats", renderer, mappedInput), bookIndex(bookIndex) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  const uint32_t bookIndex;
  // Texts and chart arrays the view points to; filled once in onEnter.
  readingstats::finished::BookStatsRows content;
  readingstats::bookStats::Head head{};
  readingstats::bookStats::Chart chart;
  const char* chartLabels[readingstats::bookStats::kMaxDailyDays] = {};
  readingstats::BarChartData chartData;
  readingstats::PagedStatsView view;

  // error (tr() text) replaces the content. Call under RenderLock.
  void fillView(const char* error, timeState::State state);
};
#endif
