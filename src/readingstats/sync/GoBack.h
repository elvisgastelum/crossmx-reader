#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "PendingPosition.h"

// The reader menu entry "Go back to 38%" of the open book: whether to show it, its text, and the calls that end it.
// The move itself stays in the pending-position file; here is only what the menu needs, so a page turn without an
// open move touches no file.
//
// Call from the loop task. label() may also be read by the render task.
class GoBack {
 public:
  // Reads the move of the book and ends a move of another book. Call when the book opens, and again after recording a
  // move for the open book; then hold the RenderLock, and close an open More panel.
  void open(const std::string& bookPath);

  // Null when there is nothing to go back to. Valid until the next open() or the end of this object.
  const char* label() const { return offered ? text : nullptr; }

  // One page was turned forward. Touches no file, so it does not delay the page.
  void pageTurned() {
    if (offered && unsavedPages < pendingPosition::GO_BACK_PAGES) ++unsavedPages;
  }
  // Counts the turned pages in the file. Call in the next loop pass, when the page is already being drawn.
  void savePagesRead(const std::string& bookPath);

  // The position to return to; the entry is gone then. Nothing when the move could not be read: the entry stays.
  std::optional<pendingPosition::Move> use(const std::string& bookPath);

  // The book was left for Home or another book. Do not call it for sleep.
  void closed(const std::string& bookPath);

 private:
  static constexpr size_t LABEL_SIZE = 40;

  bool offered = false;
  uint8_t unsavedPages = 0;
  char text[LABEL_SIZE] = "";
};

#endif
