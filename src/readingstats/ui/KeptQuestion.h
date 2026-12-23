#pragma once

#if CROSSMX_READING_STATS

#include <memory>
#include <string>

#include "PositionQuestion.h"
#include "sync/WakeSync.h"

namespace readingstats {

// The question that the sync at sleep or an earlier wake kept for a book, asked by the reader before it loads the book.
// It needs no Wi-Fi.
// Dropping it without an answer keeps the question for the next time the book opens.
class KeptQuestion {
 public:
  // Applies what is kept for this book (wakeSync::applyKept). Smart Sync moves the saved page here. Null: nothing to
  // ask. Call it before the saved page is read, on the loop task, with neither the render lock nor a framebuffer loan
  // held. It can return the framebuffer white.
  static std::unique_ptr<KeptQuestion> atOpen(GfxRenderer& renderer, const std::string& bookPath);

  // Under the render lock, when the orientation changed.
  void layout(const GfxRenderer& renderer) { box.open(renderer, continuation_); }

  // Ends the question. Continue saves the other position as the book's page, with Go back. False: it could not be
  // saved; the page stays and the question is asked at the next open.
  bool answer(const std::string& bookPath, bool continueThere);

  // The book's position here, 0 to 100.
  int localPercent() const;

  PositionQuestion box;

 private:
  wakeSync::Continuation continuation_;
};

}  // namespace readingstats

#endif
