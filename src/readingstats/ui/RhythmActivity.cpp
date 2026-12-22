#if CROSSMX_READING_STATS
#include "RhythmActivity.h"

#include <I18n.h>
#include <Memory.h>

#include <cstdio>

#include "DateNote.h"
#include "MappedInputManager.h"
#include "RhythmModel.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsSource.h"

namespace {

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
  const localStats::Today now = localStats::today();

  if (!readingstats::datesKnown(now.state)) {
    state = readingstats::dateNote(now.state);  // the never-synced note
  } else if (StatsCache::update() == StatsCache::UpdateResult::FAILED) {
    state = tr(STR_FILE_OPEN_FAILED);
  } else {
    // About 4.5 KB and 0.5 KB: too big for the task stack, freed before the screen shows.
    auto summary = makeUniqueNoThrow<StatsCache::Summary>();
    auto source = makeUniqueNoThrow<StatsSource::View>();
    today = now.day;
    if (!summary || !source) {
      state = tr(STR_MEMORY_ERROR);
    } else if (!localStats::load(*summary)) {
      state = tr(STR_FILE_OPEN_FAILED);
    } else if (summary->sessions == 0) {
      state = tr(STR_RS_NO_SESSIONS);
    } else {
      StatsSource::load(*summary, today, *source);
      if (!source->hasDays) {
        state = tr(STR_RS_CLOCK_NOT_SET);  // the clock reads before 2000
      } else {
        days = source->days;
      }
    }
  }

  uint8_t shares[readingstats::RhythmModel::kBuckets];
  // Sessions exist but none is dated: only the clock can fix that.
  if (state == nullptr && !readingstats::RhythmModel::shares(days.tod, shares)) state = tr(STR_RS_CLOCK_NOT_SET);

  RenderLock lock;
  view.clear();
  if (state != nullptr) {
    view.setStateMessage(state);
    return;
  }
  build(days, today, shares, readingstats::dateNote(now.state));
}

void RhythmActivity::build(const StatsMath::ScreenDays& days, const int32_t today,
                           const uint8_t (&shares)[readingstats::RhythmModel::kBuckets], const char* dateNote) {
  using readingstats::RhythmModel::kBuckets;

  // Headline: reader type and the share of its hours.
  const StatsMath::TimeOfDay top = readingstats::RhythmModel::headline(days.tod);
  uint8_t from = 0;
  uint8_t to = 0;
  readingstats::RhythmModel::hours(top, from, to);
  char range[16];
  snprintf(range, sizeof(range), "%u:00–%u:00", static_cast<unsigned>(from), static_cast<unsigned>(to));
  snprintf(shareText_, sizeof(shareText_), tr(STR_RS_RHYTHM_SHARE), static_cast<unsigned>(shares[top]), range);
  if (dateNote != nullptr) view.addNote(dateNote);  // dateNote outlives the view: a translation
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

void RhythmActivity::render(RenderLock&&) { view.render(renderer, mappedInput, tr(STR_RS_RHYTHM)); }
#endif
