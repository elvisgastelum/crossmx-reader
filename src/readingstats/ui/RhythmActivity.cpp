#if CROSSMX_READING_STATS
#include "RhythmActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>

#include "MappedInputManager.h"
#include "RhythmModel.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMerge.h"
#include "readingstats/sync/StatsPull.h"
#include "sync/ReadingSessionLog.h"

namespace {

constexpr int kWeeks = StatsMath::CALENDAR_WEEKS;
constexpr int kMaxCell = 36;
constexpr int kCellGap = 4;
constexpr int kSectionGap = 8;
constexpr uint16_t kDowChartHeight = 140;

const char* readerType(const StatsMath::TimeOfDay bucket) {
  switch (bucket) {
    case StatsMath::MORNING:
      return tr(STR_RS_READER_MORNING);
    case StatsMath::AFTERNOON:
      return tr(STR_RS_READER_AFTERNOON);
    case StatsMath::EVENING:
      return tr(STR_RS_READER_EVENING);
    default:
      return tr(STR_RS_READER_NIGHT);
  }
}

const char* bucketName(const StatsMath::TimeOfDay bucket) {
  switch (bucket) {
    case StatsMath::MORNING:
      return tr(STR_RS_MORNING);
    case StatsMath::AFTERNOON:
      return tr(STR_RS_AFTERNOON);
    case StatsMath::EVENING:
      return tr(STR_RS_EVENING);
    default:
      return tr(STR_RS_NIGHT);
  }
}

const char* weekdayLabel(const uint8_t weekday) {
  switch (weekday) {
    case 0:
      return tr(STR_RS_WEEKDAY_1);
    case 1:
      return tr(STR_RS_WEEKDAY_2);
    case 2:
      return tr(STR_RS_WEEKDAY_3);
    case 3:
      return tr(STR_RS_WEEKDAY_4);
    case 4:
      return tr(STR_RS_WEEKDAY_5);
    case 5:
      return tr(STR_RS_WEEKDAY_6);
    default:
      return tr(STR_RS_WEEKDAY_7);
  }
}

// The two cached server sections Rhythm merges, about 0.8 KB.
struct ServerRhythm {
  statsParsers::Summary summary;
  statsParsers::Overview overview;
};

// Merges the server cache into days, or leaves them local when a section is missing.
StatsMerge::Scope mergeServer(const StatsCache::Summary& local, const int32_t today, StatsMath::ScreenDays& days,
                              uint32_t& readingDays) {
  auto server = makeUniqueNoThrow<ServerRhythm>();
  const bool cached = server && StatsPull::loadSummary(server->summary) && StatsPull::loadOverview(server->overview);
  return StatsMerge::mergeRhythm(local, today, cached ? &server->summary : nullptr,
                                 cached ? &server->overview : nullptr, days, readingDays);
}

}  // namespace

std::unique_ptr<Activity> RhythmActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<RhythmActivity>(renderer, mappedInput);
}

void RhythmActivity::onEnter() {
  Activity::onEnter();
  load();
  requestUpdate();
}

void RhythmActivity::load() {
  const char* state = nullptr;
  StatsMath::ScreenDays days;
  int32_t today = StatsMath::NO_DAY;
  StatsMerge::Scope scope = StatsMerge::Scope::THIS_DEVICE;
  uint32_t readingDays = 0;

  if (!halClock.isAvailable()) {
    state = tr(STR_RS_NEEDS_CLOCK);
  } else if (StatsCache::update() == StatsCache::UpdateResult::FAILED) {
    state = tr(STR_FILE_OPEN_FAILED);
  } else {
    // About 4.5 KB: too big for the task stack, freed before the screen shows.
    auto summary = makeUniqueNoThrow<StatsCache::Summary>();
    today = StatsMath::today(halClock.isAvailable(), readingSessionLog::clockNow());
    if (!summary) {
      state = tr(STR_MEMORY_ERROR);
    } else if (!StatsCache::load(*summary)) {
      state = tr(STR_FILE_OPEN_FAILED);
    } else if (summary->sessions == 0) {
      state = tr(STR_RS_NO_SESSIONS);
    } else if (!summary->screenDays(true, today, days)) {
      state = tr(STR_RS_CLOCK_NOT_SET);  // the clock reads before 2000
    } else {
      scope = mergeServer(*summary, today, days, readingDays);
    }
  }

  uint8_t shares[readingstats::RhythmModel::kBuckets];
  // Sessions exist but none is dated: only the clock can fix that.
  if (state == nullptr && !readingstats::RhythmModel::shares(days.tod, shares)) state = tr(STR_RS_CLOCK_NOT_SET);

  RenderLock lock;
  view.clear();
  hasGrid_ = false;
  readingDaysValue_[0] = '\0';
  if (state != nullptr) {
    view.setStateMessage(state);
    return;
  }
  scopeText_ = StatsMerge::scopeText(scope);
  // Reading days are new with the server data; the local screen stays as it was.
  if (scope == StatsMerge::Scope::ALL_DEVICES) {
    snprintf(readingDaysValue_, sizeof(readingDaysValue_), "%u", static_cast<unsigned>(readingDays));
  }
  build(days, today, shares);
}

void RhythmActivity::build(const StatsMath::ScreenDays& days, const int32_t today,
                           const uint8_t (&shares)[readingstats::RhythmModel::kBuckets]) {
  using readingstats::RhythmModel::kBuckets;

  // Headline: reader type and the share of its hours.
  const StatsMath::TimeOfDay top = readingstats::RhythmModel::headline(days.tod);
  uint8_t from = 0;
  uint8_t to = 0;
  readingstats::RhythmModel::hours(top, from, to);
  char range[16];
  snprintf(range, sizeof(range), "%u:00–%u:00", static_cast<unsigned>(from), static_cast<unsigned>(to));
  snprintf(shareText_, sizeof(shareText_), tr(STR_RS_RHYTHM_SHARE), static_cast<unsigned>(shares[top]), range);
  view.addNote(scopeText_);
  view.addHeading(readerType(top));
  view.addNote(shareText_);

  view.addHeading(tr(STR_RS_TIME_OF_DAY));
  for (uint8_t i = 0; i < kBuckets; ++i) {
    const auto bucket = static_cast<StatsMath::TimeOfDay>(i);
    readingstats::RhythmModel::hours(bucket, from, to);
    char label[readingstats::PagedStatsView::kLabelBytes];
    char value[8];
    snprintf(label, sizeof(label), "%s %u–%u", bucketName(bucket), static_cast<unsigned>(from),
             static_cast<unsigned>(to));
    snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(shares[i]));
    view.addRow(label, value);
  }

  view.addHeading(tr(STR_RS_DAY_OF_WEEK));
  for (uint8_t i = 0; i < 7; ++i) {
    dowMinutes_[i] = days.dow[i] / 60;
    dowLabels_[i] = weekdayLabel(i);
  }
  dowChart_.values = dowMinutes_;
  dowChart_.labels = dowLabels_;
  dowChart_.count = 7;
  dowChart_.todayIndex = static_cast<int8_t>(StatsMath::weekday(today));
  dowChart_.showValues = true;
  view.addChart(&dowChart_, kDowChartHeight);

  std::copy(std::begin(days.calendar), std::end(days.calendar), calendar_);
  todayCell_ = readingstats::RhythmModel::calendarToday(today);
  snprintf(streakText_, sizeof(streakText_), tr(STR_RS_STREAK_BEST), static_cast<unsigned>(days.currentStreak),
           static_cast<unsigned>(days.longestStreak));
  // Taller than any page, so splitPages gives it the last page alone; render()
  // relies on that to draw the grid there. Must stay the last item.
  hasGrid_ = view.addChart(&gridPlaceholder_, UINT16_MAX);
}

void RhythmActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  bool changed;
  {
    RenderLock lock;
    changed = view.handleInput(mappedInput);
  }
  if (changed) requestUpdate();
}

void RhythmActivity::render(RenderLock&&) {
  if (hasGrid_ && laidOut_ && view.currentPage() + 1 == view.pageCount()) {
    renderGridPage();
    return;
  }
  view.render(renderer, mappedInput, tr(STR_RS_RHYTHM));
  laidOut_ = true;
}

// Last 12 Weeks: one column per week (oldest left), one row per weekday
// (Monday on top). Read days use the chart gray, today is solid black when read
// and outlined twice when not, other days are outlined, days after today blank.
void RhythmActivity::renderGridPage() {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int screenW = renderer.getScreenWidth();
  const int screenH = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, screenW, metrics.headerHeight}, tr(STR_RS_RHYTHM));

  const int x = metrics.contentSidePadding;
  int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int width = screenW - 2 * metrics.contentSidePadding;
  const int bottom = screenH - metrics.buttonHintsHeight - metrics.verticalSpacing;

  renderer.drawText(UI_12_FONT_ID, x, y, tr(STR_RS_LAST_12_WEEKS), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + kSectionGap / 2;
  renderer.drawText(UI_10_FONT_ID, x, y, streakText_);
  y += renderer.getLineHeight(UI_10_FONT_ID);
  if (readingDaysValue_[0] != '\0') {
    renderer.drawText(UI_10_FONT_ID, x, y, tr(STR_RS_READING_DAYS));
    const int valueWidth = renderer.getTextWidth(UI_10_FONT_ID, readingDaysValue_);
    renderer.drawText(UI_10_FONT_ID, x + width - valueWidth, y, readingDaysValue_);
    y += renderer.getLineHeight(UI_10_FONT_ID);
  }
  y += kSectionGap;

  int labelWidth = 0;
  for (uint8_t d = 0; d < 7; ++d) {
    labelWidth = std::max(labelWidth, renderer.getTextWidth(SMALL_FONT_ID, weekdayLabel(d)));
  }
  labelWidth += kCellGap * 2;
  const int pitch = std::min({kMaxCell + kCellGap, (width - labelWidth) / kWeeks, (bottom - y) / 7});
  const int cell = pitch - kCellGap;
  if (cell > 0) {
    const int smallLine = renderer.getLineHeight(SMALL_FONT_ID);
    for (uint8_t d = 0; d < 7; ++d) {
      const int rowY = y + d * pitch;
      renderer.drawText(SMALL_FONT_ID, x, rowY + (cell - smallLine) / 2, weekdayLabel(d));
      for (int w = 0; w < kWeeks; ++w) {
        const int index = w * 7 + d;
        if (todayCell_ >= 0 && index > todayCell_) continue;  // after today
        const int cellX = x + labelWidth + w * pitch;
        const bool read = calendar_[index] != 0;
        if (index == todayCell_) {
          if (read) {
            renderer.fillRect(cellX, rowY, cell, cell, true);
          } else {
            renderer.drawRect(cellX, rowY, cell, cell, 2, true);
          }
        } else if (read) {
          renderer.fillRectDither(cellX, rowY, cell, cell, Color::DarkGray);
        } else {
          renderer.drawRect(cellX, rowY, cell, cell, true);
        }
      }
    }
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", tr(STR_DIR_UP), "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
#endif
