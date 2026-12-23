#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>
#include <memory>

#include "BookStatsModel.h"
#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "activities/Activity.h"
#include "readingstats/time/TimeState.h"

// Stats for one book across all readers, opened from Finished Books or the Timeline.
// Reads the book's cache record and its server data once in onEnter, merged by
// the same rule as the list (StatsMerge); the list or the hub already ran StatsCache::update().
class BookStatsActivity final : public Activity {
 public:
  // bookIndex: StatsCache::readBook index, or StatsMerge::SERVER_ROW | the
  // ServerBooks index of a book only the server knows. nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput, uint32_t bookIndex);

  BookStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const uint32_t bookIndex)
      : Activity("RsBookStats", renderer, mappedInput), bookIndex(bookIndex) {}

  // document: the book's hash, copied. A book in progress is shown too, also one only other readers
  // read. nullptr when out of memory.
  static std::unique_ptr<Activity> createForDocument(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     const char* document);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  const uint32_t bookIndex;  // not used when document is set
  char document[SessionLogReader::DOC_ID_LENGTH + 1] = {};
  bool percentKnown = false;  // finished, or read on this reader
  bool readersCut = false;    // the figures can miss another reader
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
