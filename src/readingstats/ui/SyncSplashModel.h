#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "readingstats/sync/SplashSync.h"

namespace readingstats {

// What the "Syncing device" page says: a title, up to three lines with a mark, and a footer. No renderer, clock or SD
// card. The loop task changes it under the render lock.
class SyncSplashModel {
 public:
  enum class Mark : uint8_t { PENDING, CURRENT, DONE };
  enum Line : uint8_t { CLOCK, BOOK, STATISTICS };
  static constexpr size_t LINES = 3;

  struct Row {
    const char* text = "";
    const char* note = "";  // below the text
    Mark mark = Mark::PENDING;
    bool hidden = false;
  };

  // toBook: the wake opens the book. withBook: splashSync::syncsBook().
  void start(bool toBook, bool withBook, const char* bookTitle);

  // For splashSync::Options::onStep. True when the page must be drawn again: a step ended. Not for a step that the
  // limit or a power press cut, or that failed without a network: all others then end with it, and the result follows.
  // Not for the last step either: its picture is the result.
  bool stepChanged(syncProcess::StepId step, const splashSync::Result& result, bool online);

  // The book was moved to the position of another device, or that failed.
  void moved(const wakeSync::Continuation& continuation);
  void moveFailed();

  // The result of the run, after the answer when there was a question.
  void finish(const syncProcess::Report& report);
  // The run ended without a result to show yet: a power press, or the question box goes on top. No footer.
  void hold(const syncProcess::Report& report);

  const char* title() const { return title_; }
  const char* footer() const { return footer_; }
  const Row& row(const Line line) const { return rows_[line]; }

 private:
  void setMarks(const syncProcess::Report& report, bool running);

  bool toBook_ = false;
  bool moved_ = false;
  bool moveFailed_ = false;
  const char* title_ = "";
  const char* footer_ = "";
  Row rows_[LINES];
  char bookText_[160] = "";
  char movedText_[64] = "";
};

}  // namespace readingstats

#endif
