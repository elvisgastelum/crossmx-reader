#include <GfxRenderer.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "readingstats/ui/TimelineView.h"

// The Timeline screen: its texts, the summary and pages of a week, the steps through the journal, and its drawing.

namespace {

using namespace readingstats::timeline;
using Entry = TimelineStore::Entry;

constexpr int32_t kToday = 9847;  // 2026-12-17, a Thursday
constexpr int32_t kMonday = kToday - 3;
constexpr Heights kHeights{.page = 100, .day = 10, .book = 20, .emptyDay = 10, .cutNote = 30};

std::string docId(const size_t n) {
  char doc[33];
  std::snprintf(doc, sizeof(doc), "%032zx", n);
  return doc;
}

void read(TimelineStore& store, const int32_t day, const size_t book, const uint32_t seconds,
          const uint16_t from = 3800, const uint16_t to = 4400, const char* title = "Dune") {
  SessionLogReader::Session s{};
  std::snprintf(s.doc, sizeof(s.doc), "%s", docId(book).c_str());
  s.start = SessionLogReader::MIN_DATED_START + int64_t{day} * 86400 + 43200;
  s.seconds = seconds;
  s.fromBp = from;
  s.toBp = to;
  std::snprintf(s.title, sizeof(s.title), "%s", title);
  store.addSession(s);
}

class TimelineScreen : public ::testing::Test {
 protected:
  void SetUp() override { I18N.setLanguage(Language::EN); }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  std::unique_ptr<TimelineStore> store = std::make_unique<TimelineStore>(kToday);
  Pager pager;

  void open(const Heights& heights = kHeights) {
    pager.open(*store, kToday);
    pager.layout(heights);
  }
  // 4 h 27 min on 6 days in 3 books, the week before this one.
  void exampleWeek() {
    const int32_t monday = kMonday - 7;
    read(*store, monday, 1, 42 * 60);
    read(*store, monday + 1, 1, 60 * 60);
    read(*store, monday + 2, 2, 45 * 60);
    read(*store, monday + 3, 2, 30 * 60);
    read(*store, monday + 5, 2, 40 * 60);
    read(*store, monday + 6, 2, 20 * 60);
    read(*store, monday + 6, 3, 30 * 60);
  }
  std::string summary() const {
    char out[kSummaryBytes];
    formatSummary(out, sizeof(out), pager.summary());
    return out;
  }
};

std::string detail(const Entry& entry) {
  char out[kDetailBytes];
  formatDetail(out, sizeof(out), entry);
  return out;
}

std::string dayName(const int32_t day) {
  char out[kDayNameBytes];
  formatDayName(out, sizeof(out), day, kToday);
  return out;
}

std::string weekRange(const int32_t monday) {
  char out[kRangeBytes];
  formatWeekRange(out, sizeof(out), monday);
  return out;
}

TEST_F(TimelineScreen, RowTexts) {
  EXPECT_EQ("38% to 44%, 42 min", detail({0, 42 * 60 + 59, 3800, 4400, 0, false}));
  EXPECT_EQ("44.10% to 44.30%, 1 h 5 min", detail({0, 65 * 60, 4410, 4430, 0, false}));
  EXPECT_EQ("42 min", detail({0, 42 * 60, TimelineStore::UNKNOWN_BP, TimelineStore::UNKNOWN_BP, 0, false}));
  EXPECT_EQ("Today, Dec 17", dayName(kToday));
  EXPECT_EQ("Su, Dec 13", dayName(kMonday - 1));
  EXPECT_EQ("Dec 14 to Dec 20", weekRange(kMonday));
  I18N.setLanguage(Language::ES);
  EXPECT_EQ("38% a 44%, 42 min", detail({0, 42 * 60, 3800, 4400, 0, false}));
  EXPECT_EQ("Hoy, 17 dic", dayName(kToday));
  EXPECT_EQ("14 dic a 20 dic", weekRange(kMonday));
}

TEST_F(TimelineScreen, SummaryIsOfTheWeekShown) {
  exampleWeek();
  read(*store, kToday, 1, 59);
  open({.page = 1000, .day = 10, .book = 20, .emptyDay = 10});
  EXPECT_EQ("0 min, 1 day, 1 book", summary());
  ASSERT_TRUE(pager.flip(true));
  EXPECT_EQ(kMonday - 7, pager.monday());
  EXPECT_EQ("4 h 27 min, 6 days, 3 books", summary());
  I18N.setLanguage(Language::ES);
  EXPECT_EQ("4 h 27 min, 6 días, 3 libros", summary());
}

// Today without reading is a line, days after today are not; the journal ends with the oldest day with reading.
TEST_F(TimelineScreen, EveryDayFromTodayToTheOldestReadingIsListedOnce) {
  read(*store, kMonday - 5, 1, 600);
  read(*store, kMonday + 1, 1, 600);
  open();
  std::vector<int32_t> days;
  std::vector<bool> books;
  do {
    for (int i = pager.first(); i < pager.last(); i++) {
      days.push_back(pager.day(i));
      books.push_back(pager.item(i).isBook());
    }
  } while (pager.flip(true));
  ASSERT_EQ(static_cast<size_t>(kToday - (kMonday - 5) + 1), days.size());
  for (size_t i = 0; i < days.size(); i++) {
    EXPECT_EQ(kToday - static_cast<int32_t>(i), days[i]);
    EXPECT_EQ(days[i] == kMonday - 5 || days[i] == kMonday + 1, books[i]);
  }
}

TEST_F(TimelineScreen, AReadingDatedTomorrowComesFirst) {
  read(*store, kToday + 1, 1, 600);
  open();
  EXPECT_EQ(kToday + 1, pager.day(0));
  EXPECT_EQ(kToday, pager.day(1));
}

TEST_F(TimelineScreen, AWeekSplitsBetweenBooksAndTheNextPageRepeatsTheDay) {
  for (size_t book = 1; book <= 6; book++) read(*store, kToday, book, book * 60);
  open();  // the name and four books are 90 px
  EXPECT_EQ(0, pager.first());
  EXPECT_EQ(4, pager.last());
  EXPECT_EQ(30, pager.height(0));
  EXPECT_EQ(20, pager.height(1));
  ASSERT_TRUE(pager.flip(true));
  EXPECT_EQ(4, pager.first());
  EXPECT_EQ(6, pager.last());
  EXPECT_TRUE(pager.showsDay(4));
  EXPECT_FALSE(pager.showsDay(5));
  EXPECT_EQ(30, pager.height(4));
  EXPECT_EQ((1u + 2 + 3 + 4 + 5 + 6) * 60, pager.daySeconds(4));
  EXPECT_FALSE(pager.canFlip(true));
}

TEST_F(TimelineScreen, PagesNeverPassTheirHeight) {
  for (int32_t day = kToday; day > kToday - 60; day -= 2) {
    for (int32_t book = 0; book < 1 + day % 5; book++) read(*store, day, 1 + book, 600);
  }
  for (const int page : {40, 95, 100, 333}) {
    open({.page = page, .day = 10, .book = 20, .emptyDay = 10});
    size_t books = 0;
    do {
      int height = 0;
      for (int i = pager.first(); i < pager.last(); i++) {
        height += pager.height(i);
        books += pager.item(i).isBook();
      }
      EXPECT_LE(height, page);
      EXPECT_LT(pager.first(), pager.last());
    } while (pager.flip(true));
    EXPECT_EQ(store->size(), books);
  }
}

TEST_F(TimelineScreen, StepsVisitEveryBookAndComeBackTheSameWay) {
  exampleWeek();
  read(*store, kToday, 1, 600);
  read(*store, kMonday - 30, 1, 600);  // weeks without a book between
  open();
  std::vector<int> down;
  std::vector<int> up;
  const auto selected = [this] { return pager.selected() < 0 ? -1 : int{pager.item(pager.selected()).entry}; };
  down.push_back(selected());
  while (pager.canStep(true)) {
    ASSERT_TRUE(pager.step(true));
    down.push_back(selected());
  }
  EXPECT_FALSE(pager.step(true));
  up.push_back(selected());
  while (pager.canStep(false)) {
    ASSERT_TRUE(pager.step(false));
    up.push_back(selected());
  }
  EXPECT_FALSE(pager.step(false));
  std::reverse(up.begin(), up.end());
  EXPECT_EQ(down, up);
  std::vector<int> books;
  std::copy_if(down.begin(), down.end(), std::back_inserter(books), [](const int entry) { return entry >= 0; });
  ASSERT_EQ(store->size(), books.size());
  for (size_t i = 0; i < books.size(); i++) EXPECT_EQ(static_cast<int>(i), books[i]);
  EXPECT_NE(down.end(), std::find(down.begin(), down.end(), -1));  // a page without a book is shown too
}

TEST_F(TimelineScreen, ANewLayoutKeepsTheSelectedBookOnThePage) {
  for (size_t book = 1; book <= 12; book++) read(*store, kToday, book, 600);
  open();
  for (int i = 0; i < 6; i++) ASSERT_TRUE(pager.step(true));
  const int selected = pager.selected();
  ASSERT_EQ(6, selected);
  for (const int page : {60, 1000, 35, 100}) {
    pager.layout({.page = page, .day = 10, .book = 20, .emptyDay = 10});
    EXPECT_EQ(selected, pager.selected());
    EXPECT_LE(pager.first(), selected);
    EXPECT_GT(pager.last(), selected);
  }
}

TEST_F(TimelineScreen, OnlyBooksOfThePageCanBeSelected) {
  read(*store, kMonday, 1, 600);
  open();
  EXPECT_EQ(3, pager.selected());
  for (const int item : {-1, 0, 2, 4}) EXPECT_FALSE(pager.select(item)) << item;
  EXPECT_EQ(3, pager.selected());
  EXPECT_TRUE(pager.select(3));
}

// 48 books are the most a store holds: more drop the oldest days whole.
TEST_F(TimelineScreen, ACutShowsInItsWeekAndDaysBeforeItAreUnknown) {
  for (int32_t day = 0; day < 60; day++) read(*store, kToday - 59 + day, 1 + day, 600);
  ASSERT_EQ(kToday - 48, store->cutDay());
  open();
  EXPECT_FALSE(pager.showsCut());
  while (pager.flip(true)) {
  }
  EXPECT_TRUE(pager.showsCut());

  // Another reader's days are cut, but this reader read before and after them.
  store = std::make_unique<TimelineStore>(kToday);
  read(*store, kToday, 1, 600);
  read(*store, kMonday - 10, 1, 600);
  auto rows = std::make_unique<statsParsers::DeviceBooks>();
  auto days = std::make_unique<statsParsers::DeviceDays>();
  std::snprintf(rows->deviceId, sizeof(rows->deviceId), "DEV00001");
  std::snprintf(days->deviceId, sizeof(days->deviceId), "DEV00001");
  days->newestDay = kToday;
  days->cutDay = kMonday + 1;
  store->addDevice(*rows, *days);
  ASSERT_EQ(kMonday + 1, store->cutDay());
  open({.page = 1000, .day = 10, .book = 20, .emptyDay = 10});
  ASSERT_TRUE(pager.showsCut());
  EXPECT_FALSE(pager.isUnknown(0));  // today, a book
  EXPECT_FALSE(pager.isUnknown(1));  // Wednesday, whole
  EXPECT_TRUE(pager.isUnknown(2));
  EXPECT_TRUE(pager.isUnknown(3));
}

TEST_F(TimelineScreen, OpensOnTheFirstPageAlsoWhenItHasNoBook) {
  read(*store, kMonday, 1, 600);
  open({.page = 25, .day = 10, .book = 20, .emptyDay = 10});
  EXPECT_EQ(0, pager.first());
  EXPECT_EQ(kToday, pager.day(pager.first()));
  EXPECT_EQ(-1, pager.selected());
}

struct Screen {
  int width, height;
};

// The body as TimelineActivity::render() builds it, with the hints below or beside it.
Area areaOf(const Screen& screen) {
  const bool wide = screen.width > screen.height;
  return {29, 103, screen.width - 2 * 29 - (wide ? 40 : 0), screen.height - 103 - 19 - (wide ? 0 : 40)};
}

TEST_F(TimelineScreen, DrawsInsideItsAreaWithoutOverlap) {
  const char* longTitle = "Die unerträgliche Leichtigkeit des Seins und andere lange Titel für den Bildschirm";
  for (int32_t day = kToday; day > kToday - 60; day--) {
    if (day % 4 == 0) continue;
    for (int32_t book = 0; book < 1 + day % 5; book++) {
      read(*store, day, 1 + day % 9 + book, 11 * 3600 + 59 * 60, 4410, book == 0 ? 10000 : 4430, longTitle);
    }
  }
  statsParsers::DeviceBooks rows{};
  statsParsers::DeviceDays days{};
  rows.cut = true;  // othersCut()
  days.newestDay = kToday;
  days.cutDay = kToday - 20;
  store->addDevice(rows, days);
  ASSERT_TRUE(store->othersCut());
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    for (const Screen& screen : {Screen{480, 800}, Screen{528, 792}, Screen{800, 480}}) {
      const GfxRenderer renderer(screen.width, screen.height);
      const Area area = areaOf(screen);
      const Notes notes{tr(STR_RS_ESTIMATED_NOTE), tr(STR_RS_HELD_HIDDEN), tr(STR_RS_CUT_READERS)};
      const Layout layout = measure(renderer, area, *store, notes);
      open(layout.heights);
      EXPECT_GE(layout.heights.page - layout.heights.cutNote, layout.heights.day + layout.heights.book);
      do {
        renderer.clearScreen();
        draw(renderer, layout, pager, *store);
        for (size_t i = 0; i < renderer.texts.size(); i++) {
          const auto& a = renderer.texts[i];
          EXPECT_GE(a.box.x, area.x) << a.text;
          EXPECT_LE(a.box.x + a.box.width, area.x + area.width) << a.text;
          EXPECT_GE(a.box.y, area.y) << a.text;
          EXPECT_LE(a.box.y + a.box.height, area.y + area.height) << a.text;
          for (size_t j = i + 1; j < renderer.texts.size(); j++) {
            const auto& b = renderer.texts[j];
            const bool apart = a.box.x + a.box.width <= b.box.x || b.box.x + b.box.width <= a.box.x ||
                               a.box.y + a.box.height <= b.box.y || b.box.y + b.box.height <= a.box.y;
            EXPECT_TRUE(apart) << a.text << " / " << b.text;
          }
        }
        for (const auto& shape : renderer.shapes) {
          EXPECT_GE(shape.x, area.x);
          EXPECT_LE(shape.x + shape.width, area.x + area.width);
          EXPECT_LE(shape.y + shape.height, area.y + area.height);
        }
      } while (pager.flip(true));
    }
  }
}

TEST_F(TimelineScreen, DrawsTheExampleRowsTheBadgeAndADotPerDay) {
  read(*store, kToday, 1, 42 * 60, 3800, 4400, "Dune");
  read(*store, kMonday, 2, 600, 9000, 9900, "Botchan");
  const GfxRenderer renderer(480, 800);
  const Layout layout = measure(renderer, areaOf({480, 800}), *store, {});
  open(layout.heights);
  draw(renderer, layout, pager, *store);
  std::vector<std::string> texts;
  for (const auto& text : renderer.texts) texts.push_back(text.text);
  EXPECT_EQ((std::vector<std::string>{"52 min, 2 days, 2 books", "Today, Dec 17", "42 min", "Dune",
                                      "38% to 44%, 42 min", "We, Dec 16", "No reading", "Tu, Dec 15", "No reading",
                                      "Mo, Dec 14", "10 min", "Finished", "Botchan", "90% to 99%, 10 min"}),
            texts);
  std::set<int> dots;
  for (const auto& shape : renderer.shapes) {
    if (shape.width == 10 && shape.height == 10) dots.insert(shape.y);
  }
  EXPECT_EQ(4u, dots.size());

  // A tap finds the row that was drawn there.
  for (const auto& text : renderer.texts) {
    const int item = itemAt(layout, pager, text.box.y + text.box.height / 2);
    if (text.text == "Dune") EXPECT_EQ(0, item);
    if (text.text == "We, Dec 16") EXPECT_EQ(1, item);
    if (text.text == "Botchan") EXPECT_EQ(3, item);
  }
  EXPECT_EQ(-1, itemAt(layout, pager, 0));
  EXPECT_EQ(-1, itemAt(layout, pager, 799));
}

// As FinishedFitTest: the header's count is drawn in the small font, beside a centered title or a back button.
TEST_F(TimelineScreen, HeaderTitleAndWeekFit) {
  const GfxRenderer renderer(480, 800);
  constexpr int kContent = 480 - 2 * 18;
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    const int title = renderer.getTextWidth(UI_12_FONT_ID, tr(STR_RS_TIMELINE), EpdFontFamily::BOLD);
    for (int32_t week = 0; week < 53; week++) {
      const std::string range = weekRange(kMonday + 7 * week);
      const int label = renderer.getTextWidth(SMALL_FONT_ID, range.c_str()) + 6;
      EXPECT_LE(title + 2 * label, kContent) << range;
      EXPECT_LE(title + label, kContent - 56) << range;
    }
  }
}

}  // namespace
