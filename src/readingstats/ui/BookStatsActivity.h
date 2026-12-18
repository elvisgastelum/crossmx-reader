#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>
#include <memory>

#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"

// Stats for one finished book, opened from Finished Books. Reads the book's
// cache record once in onEnter; the list already ran StatsCache::update().
class BookStatsActivity final : public Activity {
 public:
  // bookIndex: StatsCache::readBook index. nullptr when out of memory.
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

  // nullptr shows the error state. Call under RenderLock.
  void fillView(const StatsCache::Book* book);
};
#endif
