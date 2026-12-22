#if CROSSMX_READING_STATS
#include "SleepStats.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Utf8.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "DateFormat.h"
#include "SessionLogReader.h"
#include "StatsMath.h"

namespace readingstats::SleepStats {

Style decode(const uint8_t* bytes, const size_t size) {
  if (bytes == nullptr || size < FILE_SIZE || bytes[0] != VERSION || bytes[1] >= STYLE_COUNT) return Style::Off;
  return static_cast<Style>(bytes[1]);
}

Style load() {
  if (!Storage.exists(PATH)) return Style::Off;
  HalFile file = Storage.open(PATH);
  if (!file) return Style::Off;
  uint8_t bytes[FILE_SIZE] = {};
  const int read = file.read(bytes, FILE_SIZE);
  file.close();
  return read == static_cast<int>(FILE_SIZE) ? decode(bytes, FILE_SIZE) : Style::Off;
}

bool save(const Style style) {
  // Two bytes in place: a write cut short leaves a short file, which reads as Off.
  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) {
    LOG_ERR("RSSLP", "Cannot open %s", PATH);
    return false;
  }
  const uint8_t bytes[FILE_SIZE] = {VERSION, static_cast<uint8_t>(style)};
  const bool written = file.write(bytes, FILE_SIZE) == FILE_SIZE;
  return file.close() && written;
}

void keepStatsWithSleepImage(const uint8_t sleepScreen) {
  const Style stored = load();
  const Style wanted = styleForSleepImage(sleepScreen, stored);
  // On a failed write the old style stays: the image is set, the stats page may still show.
  if (wanted != stored && !save(wanted)) LOG_ERR("RSSLP", "Cannot keep stats with the sleep image");
}

const char* styleName(const Style style) {
  switch (style) {
    case Style::Full:
      return tr(STR_RS_SLEEP_FULL);
    case Style::CoverBand:
      return tr(STR_RS_SLEEP_BAND);
    case Style::CustomBand:
      return tr(STR_RS_SLEEP_CUSTOM_BAND);
    default:
      return "";
  }
}

namespace {

void duration(char* out, const size_t size, const uint32_t seconds) {
  if (!DateFormat::formatDuration(out, size, seconds)) out[0] = '\0';
}

// Long date of a StatsMath day; empty when it cannot be formatted.
void longDate(char* out, const size_t size, const int32_t day) {
  out[0] = '\0';
  // Day 0 is 2000-01-01; gmtime_r turns the day back into a calendar date.
  const time_t midnight = static_cast<time_t>(SessionLogReader::MIN_DATED_START + static_cast<int64_t>(day) * 86400);
  struct tm date = {};
  if (gmtime_r(&midnight, &date) == nullptr ||
      !DateFormat::formatLongDate(out, size, static_cast<uint16_t>(date.tm_year + 1900),
                                  static_cast<uint8_t>(date.tm_mon + 1), static_cast<uint8_t>(date.tm_mday))) {
    out[0] = '\0';
  }
}

// Title and progress of the current book; the caller has decided there is one.
void setBook(FullPage& page, const char* title, const int progress) {
  page.hasBook = true;
  snprintf(page.title, sizeof(page.title), "%s", title);
  page.progress = static_cast<int8_t>(progress < 0 ? -1 : progress);
  if (page.progress >= 0) snprintf(page.progressText, sizeof(page.progressText), "%d%%", page.progress);
}

// Cuts a string that snprintf shortened inside a UTF-8 character back to the last whole one.
void trimToCharacter(char* text, const size_t length) {
  text[utf8SafeTruncateBuffer(text, static_cast<int>(length))] = '\0';
}

}  // namespace

void fillFullPage(const StatsCache::Summary& summary, const bool hasClockChip, const int32_t today,
                  const char* bookTitle, const int bookProgress, FullPage& page, const char* note) {
  page = FullPage{};
  page.note = note;

  StatsMath::ScreenDays days;
  page.dated = summary.screenDays(hasClockChip, today, days);
  if (page.dated) {
    char date[FullPage::kTextBytes];
    longDate(date, sizeof(date), today);
    if (date[0] != '\0') {
      snprintf(page.todayLabel, sizeof(page.todayLabel), "%s \xc2\xb7 %s", tr(STR_RS_TODAY), date);
    } else {
      snprintf(page.todayLabel, sizeof(page.todayLabel), "%s", tr(STR_RS_TODAY));
    }
    duration(page.todayValue, sizeof(page.todayValue), days.todaySeconds);
    char streak[FullPage::kTextBytes];
    snprintf(streak, sizeof(streak), tr(STR_RS_DAY_STREAK), static_cast<unsigned>(days.currentStreak));
    snprintf(page.streakLine, sizeof(page.streakLine), "%s \xc2\xb7 %s", tr(STR_RS_OF_READING), streak);

    duration(page.boxes[page.boxCount].value, FullPage::kValueBytes, days.sevenDayAvgSeconds);
    page.boxes[page.boxCount++].label = tr(STR_RS_AVG_7_DAY_SHORT);
    duration(page.boxes[page.boxCount].value, FullPage::kValueBytes, days.thisWeekSeconds);
    page.boxes[page.boxCount++].label = tr(STR_RS_THIS_WEEK_SHORT);
  }
  snprintf(page.boxes[page.boxCount].value, FullPage::kValueBytes, "%u",
           static_cast<unsigned>(summary.totals().booksFinished));
  page.boxes[page.boxCount++].label = tr(STR_RS_BOOKS_FINISHED);

  const bool finished = bookProgress >= 0 && StatsMath::isFinished(static_cast<uint16_t>(bookProgress * 100));
  if (bookTitle != nullptr && bookTitle[0] != '\0' && !finished) setBook(page, bookTitle, bookProgress);
}

void fillSplashPage(const StatsCache::Summary& summary, const bool datesKnown, const int32_t today,
                    const SplashBook* book, FullPage& page, const char* note) {
  fillFullPage(summary, datesKnown, today, nullptr, -1, page, note);
  if (book == nullptr || book->title == nullptr || book->title[0] == '\0') return;
  setBook(page, book->title, book->progress > 100 ? 100 : book->progress);
  trimToCharacter(page.title, strnlen(page.title, sizeof(page.title)));
  if (book->author != nullptr) {
    snprintf(page.author, sizeof(page.author), "%s", book->author);
    trimToCharacter(page.author, strnlen(page.author, sizeof(page.author)));
  }
}

}  // namespace readingstats::SleepStats
#endif
