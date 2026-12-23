#if CROSSMX_READING_STATS
#include "KeptQuestion.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>

#include <cmath>
#include <utility>

#include "activities/RenderLock.h"

namespace readingstats {

std::unique_ptr<KeptQuestion> KeptQuestion::atOpen(GfxRenderer& renderer, const std::string& bookPath) {
  wakeSync::Continuation continuation;
  if (!wakeSync::applyKept(renderer, bookPath, /*canAsk=*/true, continuation)) {
    LOG_ERR("KEPT", "Kept position not applied");
  }
  if (continuation.kind != wakeSync::Continuation::Kind::ASK) return nullptr;
  // On the heap: few books open with a question, and the reader would carry its texts all the time.
  auto question = makeUniqueNoThrow<KeptQuestion>();
  if (!question) {
    LOG_ERR("KEPT", "Out of memory for the question");
    return nullptr;
  }
  question->continuation_ = std::move(continuation);
  RenderLock lock;
  question->layout(renderer);
  return question;
}

bool KeptQuestion::answer(const std::string& bookPath, const bool continueThere) {
  if (continueThere) return wakeSync::continueThere(bookPath, continuation_);
  wakeSync::stayHere(continuation_);
  return true;
}

int KeptQuestion::localPercent() const { return static_cast<int>(std::lround(continuation_.localPercentage * 100.0f)); }

}  // namespace readingstats

#endif
