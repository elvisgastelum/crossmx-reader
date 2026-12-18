#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>
#include <memory>

#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"
#include "readingstats/StatsMerge.h"

// Stats for one finished book, opened from Finished Books. Reads the book's
// cache record and its server data once in onEnter, merged by the same rule as
// the list (StatsMerge); the list already ran StatsCache::update().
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
  const char* weekLabels[StatsCache::BOOK_WEEKS] = {};
  readingstats::BarChartData chart;
  readingstats::PagedStatsView view;

  // book nullptr shows error (tr() text) as the state. Call under RenderLock.
  void fillView(const StatsMerge::MergedBook* book, StatsMerge::Scope scope, const char* error);
};
#endif
