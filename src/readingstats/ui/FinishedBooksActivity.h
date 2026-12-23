#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <memory>

#include "FinishedBooksRows.h"
#include "activities/UiListActivity.h"

// Finished books, newest first, under a heading per month with its count. The header
// shows the books of this year ("31 this year"). With the whole activity in the server
// cache the list adds the books finished on other devices (StatsMerge), else it holds the
// local ones. Confirm opens Book Stats; Back from it returns here with the same row selected.
class FinishedBooksActivity final : public UiListActivity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  FinishedBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("RsFinishedBooks", renderer, mappedInput) {}

  void onEnter() override;

 private:
  // Rows are built once in onEnter, in one block sized to the finished-book
  // count (at most finished::kMaxRows x 112 bytes; fewer of the newest when that
  // block does not fit), and freed with the activity. The server books (about
  // 6.5 KB) are held only while the rows are built. The row provider only
  // hands out pointers into them and into heading, so a repaint never allocates.
  std::unique_ptr<readingstats::finished::ListRow[]> rows;
  size_t rowCount = 0;
  char summary[readingstats::finished::kSummaryBytes] = {};  // right side of the header
  // Text of the last month heading: list() draws a row before it asks for the next one.
  char heading[readingstats::finished::kHeadingBytes] = {};
  bool grouped = false;                // month headings; false while no date is known
  const char* stateMessage = nullptr;  // empty or error state; nullptr shows the list
  const char* note = nullptr;          // tr() text of the date note; nullptr when the dates are trusted
  const char* readersNote = nullptr;   // tr() text when the books of the other readers are missing

  void loadRows();
  static void provideRow(void* ctx, uint16_t index, freeink::ui::ListItem& item);

  int listCount() const override { return static_cast<int>(rowCount); }
  const char* headerTitle() const override { return tr(STR_RS_FINISHED_BOOKS); }
  void drawChrome() override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void drawFooter() override;
};
#endif
