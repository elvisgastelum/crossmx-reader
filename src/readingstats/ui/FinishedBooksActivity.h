#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <memory>

#include "FinishedBooksRows.h"
#include "activities/UiListActivity.h"

// Finished books, newest first, with a scope line and a summary line above the
// first row. With the whole activity in the server cache the list adds the books
// finished on other devices (StatsMerge), else it is this device's. Confirm opens Book Stats; Back
// from it returns here with the same row selected.
class FinishedBooksActivity final : public UiListActivity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  FinishedBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("RsFinishedBooks", renderer, mappedInput) {}

  void onEnter() override;

 private:
  // Rows are built once in onEnter, in one block sized to the finished-book
  // count (at most finished::kMaxRows x 136 bytes; fewer of the newest when that
  // block does not fit), and freed with the activity. The server books (about
  // 3.4 KB) are held only while the rows are built. The row provider only
  // hands out pointers into them, so a repaint never allocates.
  std::unique_ptr<readingstats::finished::ListRow[]> rows;
  size_t rowCount = 0;
  char summary[readingstats::finished::kSummaryBytes] = {};
  const char* stateMessage = nullptr;  // empty or error state; nullptr shows the list
  const char* scopeText = nullptr;     // tr() text of the scope line

  void loadRows();
  static void provideRow(void* ctx, uint16_t index, freeink::ui::ListItem& item);

  int listCount() const override { return static_cast<int>(rowCount); }
  const char* headerTitle() const override { return tr(STR_RS_FINISHED_BOOKS); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void drawFooter() override;
};
#endif
