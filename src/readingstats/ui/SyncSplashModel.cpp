#if CROSSMX_READING_STATS
#include "SyncSplashModel.h"

#include <I18n.h>
#include <Utf8.h>

#include <cstdio>
#include <cstring>

#include "PositionText.h"
#include "readingstats/sync/StatsSteps.h"

namespace readingstats {

namespace {
using syncProcess::Outcome;
using syncProcess::Status;
using syncProcess::StepId;

bool ended(const Status status) { return status != Status::PENDING && status != Status::RUNNING; }
bool good(const Status status) { return status == Status::DONE || status == Status::SKIPPED; }
}  // namespace

void SyncSplashModel::start(const bool toBook, const bool withBook, const char* bookTitle) {
  *this = SyncSplashModel{};
  toBook_ = toBook;
  title_ = tr(STR_RS_CATCHING_UP);
  footer_ = tr(STR_RS_PRESS_POWER_TO_SKIP);
  snprintf(bookText_, sizeof(bookText_), tr(STR_RS_YOUR_PLACE_IN), bookTitle);
  bookText_[utf8SafeTruncateBuffer(bookText_, static_cast<int>(strlen(bookText_)))] = '\0';
  rows_[CLOCK].text = tr(STR_CLOCK);
  rows_[BOOK].text = bookText_;
  rows_[BOOK].hidden = !withBook;
  rows_[STATISTICS].text = tr(STR_RS_READING_STATISTICS);
  setMarks({}, true);
  for (size_t i = 0; i < LINES; i++) drawn_[i] = {rows_[i].mark, rows_[i].hidden};
}

bool SyncSplashModel::stepChanged(const StepId step, const splashSync::Result& result, const bool online) {
  rows_[BOOK].hidden = result.bookLineHidden;
  if (result.report[step].status != Status::RUNNING) return false;
  bool failed = false;
  for (const auto& entry : result.report.steps) failed |= entry.status == Status::FAILED;
  if (failed && !online) return false;
  setMarks(result.report, true);
  bool changed = false;
  for (size_t i = 0; i < LINES; i++) {
    if (rows_[i].hidden && drawn_[i].hidden) continue;
    changed |= rows_[i].mark != drawn_[i].mark || rows_[i].hidden != drawn_[i].hidden;
    drawn_[i] = {rows_[i].mark, rows_[i].hidden};
  }
  return changed;
}

void SyncSplashModel::setMarks(const syncProcess::Report& report, const bool running) {
  const Status up = report[StepId::STATS_UP].status;
  const Status down = report[StepId::STATS_DOWN].status;
  rows_[STATISTICS].hidden = statsSteps::lineHidden(report);
  rows_[CLOCK].mark = good(report[StepId::CLOCK].status) ? Mark::DONE : Mark::PENDING;
  rows_[BOOK].mark = moved_ || (good(report[StepId::BOOK].status) && !moveFailed_) ? Mark::DONE : Mark::PENDING;
  rows_[STATISTICS].mark = good(up) && good(down) ? Mark::DONE : Mark::PENDING;
  if (!running) return;
  // The first step that has not ended; a line that is hidden cannot be the current one.
  constexpr struct {
    StepId step;
    Line line;
  } ORDER[] = {
      {StepId::CLOCK, CLOCK}, {StepId::STATS_UP, STATISTICS}, {StepId::BOOK, BOOK}, {StepId::STATS_DOWN, STATISTICS}};
  for (const auto& entry : ORDER) {
    if (ended(report[entry.step].status) || rows_[entry.line].hidden) continue;
    rows_[entry.line].mark = Mark::CURRENT;
    return;
  }
}

void SyncSplashModel::moved(const wakeSync::Continuation& continuation) {
  const PositionText text(continuation.localPercentage, continuation.remote.percentage);
  snprintf(movedText_, sizeof(movedText_), tr(STR_RS_SYNC_MOVED), text.from, text.to);
  rows_[BOOK].note = movedText_;
  moved_ = true;
}

void SyncSplashModel::moveFailed() {
  rows_[BOOK].note = tr(STR_SAVE_PROGRESS_FAILED);
  moveFailed_ = true;
}

void SyncSplashModel::finish(const syncProcess::Report& report) {
  setMarks(report, false);
  const bool caughtUp = report.outcome == Outcome::DONE && !moveFailed_;
  title_ = caughtUp ? tr(STR_RS_ALL_CAUGHT_UP) : tr(STR_RS_NOT_SYNCED);
  if (report.outcome == Outcome::NO_WIFI) {
    footer_ = toBook_ ? tr(STR_RS_NO_WIFI_OPENING_BOOK) : tr(STR_CLOCK_SYNC_NO_WIFI);
  } else {
    footer_ = toBook_ ? tr(STR_RS_OPENING_BOOK) : "";
  }
}

void SyncSplashModel::hold(const syncProcess::Report& report) {
  setMarks(report, false);
  footer_ = "";
}

}  // namespace readingstats
#endif
