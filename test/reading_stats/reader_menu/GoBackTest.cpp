#include <HalStorage.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "GoBack.h"
#include "sync/SyncEngine.h"

namespace pp = pendingPosition;

namespace {

const std::string BOOK_PATH = "/books/a.epub";
const std::string OTHER_PATH = "/books/b.epub";
const std::string BOOK = "0123456789abcdef0123456789abcdef";
const std::string OTHER = "fedcba9876543210fedcba9876543210";

int documentIds = 0;
bool bookReadable = true;

pp::Move move(const float oldPercentage = 0.38f, const uint16_t page = 7) {
  return {3, page, 20, 1234u, oldPercentage, 0.61f};
}

std::string labelOf(const GoBack& goBack) { return goBack.label() ? goBack.label() : "(none)"; }

// Pages turned in one loop pass, saved in the next.
void read(GoBack& goBack, const int pages) {
  for (int i = 0; i < pages; ++i) goBack.pageTurned();
  goBack.savePagesRead(BOOK_PATH);
}

bool stored(const std::string& book = BOOK) {
  pp::Move out;
  return pp::loadMove(book, out);
}

}  // namespace

std::string syncEngine::documentId(const std::string& bookPath) {
  ++documentIds;
  if (!bookReadable) return "";
  return bookPath == BOOK_PATH ? BOOK : OTHER;
}

class GoBackTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::resetCut();
    documentIds = 0;
    bookReadable = true;
    I18N.setLanguage(Language::EN);
  }
  void TearDown() override {
    I18N.setLanguage(Language::EN);
    fake::resetCut();
    fake::reset();
  }

  // The book opens after an automatic move.
  void openMoved() {
    ASSERT_TRUE(pp::recordMove(BOOK, move()));
    goBack.open(BOOK_PATH);
    ASSERT_NE(goBack.label(), nullptr);
  }

  GoBack goBack;
};

TEST_F(GoBackTest, NoMoveShowsNoEntryAndDoesNotReadTheBook) {
  goBack.open(BOOK_PATH);
  EXPECT_EQ(goBack.label(), nullptr);
  read(goBack, 3);
  EXPECT_FALSE(goBack.use(BOOK_PATH).has_value());
  goBack.closed(BOOK_PATH);
  EXPECT_EQ(documentIds, 0);
  EXPECT_EQ(fake::mutations, 0);
}

TEST_F(GoBackTest, LabelHoldsTheOldPercent) {
  openMoved();
  EXPECT_EQ(labelOf(goBack), "Go back to 38%");

  I18N.setLanguage(Language::ES);
  goBack.open(BOOK_PATH);
  EXPECT_EQ(labelOf(goBack), "Volver al 38%");

  I18N.setLanguage(Language::EN);
  for (const auto& [fraction, text] :
       {std::pair{0.0f, "Go back to 0%"}, std::pair{0.376f, "Go back to 38%"}, std::pair{1.0f, "Go back to 100%"}}) {
    ASSERT_TRUE(pp::recordMove(BOOK, move(fraction)));
    goBack.open(BOOK_PATH);
    EXPECT_EQ(labelOf(goBack), text);
  }
}

TEST_F(GoBackTest, OnlyTheMovedBookShowsTheEntry) {
  ASSERT_TRUE(pp::recordMove(OTHER, move()));
  goBack.open(BOOK_PATH);
  EXPECT_EQ(goBack.label(), nullptr);

  // A kept remote position alone is no move.
  ASSERT_TRUE(pp::keepRemote(BOOK, {OTHER, "/body/p[1]", 0.5f, 1780000000, {}}));
  goBack.open(BOOK_PATH);
  EXPECT_EQ(goBack.label(), nullptr);
}

TEST_F(GoBackTest, UseReturnsTheOldPositionOnce) {
  openMoved();
  const auto used = goBack.use(BOOK_PATH);
  ASSERT_TRUE(used.has_value());
  EXPECT_EQ(used->spineIndex, 3);
  EXPECT_EQ(used->pageNumber, 7);
  EXPECT_EQ(used->pageCount, 20);
  EXPECT_EQ(used->visibleTextOffset, 1234u);

  EXPECT_EQ(goBack.label(), nullptr);
  EXPECT_FALSE(goBack.use(BOOK_PATH).has_value());
  EXPECT_FALSE(stored());
}

TEST_F(GoBackTest, TheEntryStaysWhenTheMoveCannotBeRead) {
  openMoved();
  bookReadable = false;
  EXPECT_FALSE(goBack.use(BOOK_PATH).has_value());
  EXPECT_NE(goBack.label(), nullptr);

  bookReadable = true;
  EXPECT_TRUE(goBack.use(BOOK_PATH).has_value());
}

TEST_F(GoBackTest, ATurnTouchesNoFileUntilItIsSaved) {
  openMoved();
  fake::resetCut();
  documentIds = 0;
  goBack.pageTurned();
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(documentIds, 0);
  goBack.savePagesRead(BOOK_PATH);
  EXPECT_GT(fake::mutations, 0);

  // Nothing new to save.
  fake::resetCut();
  documentIds = 0;
  goBack.savePagesRead(BOOK_PATH);
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(documentIds, 0);
}

TEST_F(GoBackTest, OpeningAnotherBookEndsAMoveLeftOpenBySleep) {
  openMoved();
  // The device woke to Home, so no reader reported that the book was left.
  GoBack other;
  other.open(OTHER_PATH);
  EXPECT_EQ(other.label(), nullptr);
  EXPECT_FALSE(stored());
}

TEST_F(GoBackTest, OpeningAnotherBookKeepsTheRemotePosition) {
  const pp::RemotePosition remote{OTHER, "/body/p[1]", 0.5f, 1780000000, {}};
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  ASSERT_TRUE(pp::keepRemote(BOOK, remote));
  goBack.open(OTHER_PATH);
  EXPECT_FALSE(stored());
  pp::RemotePosition kept;
  ASSERT_TRUE(pp::loadRemote(BOOK, kept));
  EXPECT_EQ(kept, remote);
}

TEST_F(GoBackTest, EndsAfterTwoPagesRead) {
  openMoved();
  read(goBack, 0);
  read(goBack, 1);
  EXPECT_EQ(labelOf(goBack), "Go back to 38%");
  read(goBack, 1);
  EXPECT_EQ(goBack.label(), nullptr);
  EXPECT_FALSE(stored());
}

TEST_F(GoBackTest, AQueuedRunOfTurnsCountsEveryPage) {
  openMoved();
  read(goBack, 5);
  EXPECT_EQ(goBack.label(), nullptr);
  EXPECT_FALSE(stored());
}

TEST_F(GoBackTest, APageOfABookThatCannotBeReadIsNotCounted) {
  openMoved();
  bookReadable = false;
  read(goBack, 2);
  EXPECT_NE(goBack.label(), nullptr);
  EXPECT_TRUE(stored());
}

TEST_F(GoBackTest, ClosingTheBookEndsIt) {
  openMoved();
  goBack.closed(BOOK_PATH);
  EXPECT_EQ(goBack.label(), nullptr);
  EXPECT_FALSE(stored());

  GoBack reopened;
  reopened.open(BOOK_PATH);
  EXPECT_EQ(reopened.label(), nullptr);
}

TEST_F(GoBackTest, StaysAfterSleepWithThePagesAlreadyRead) {
  openMoved();
  read(goBack, 1);

  // Sleep drops the reader without closed(); the wake opens the book again.
  GoBack afterWake;
  afterWake.open(BOOK_PATH);
  EXPECT_EQ(labelOf(afterWake), "Go back to 38%");
  read(afterWake, 1);
  EXPECT_EQ(afterWake.label(), nullptr);
  EXPECT_FALSE(stored());
}

TEST_F(GoBackTest, ANewerMoveReplacesIt) {
  openMoved();
  read(goBack, 1);
  ASSERT_TRUE(pp::recordMove(BOOK, move(0.61f, 9)));
  goBack.open(BOOK_PATH);
  EXPECT_EQ(labelOf(goBack), "Go back to 61%");

  // The page count starts again.
  read(goBack, 1);
  ASSERT_NE(goBack.label(), nullptr);
  const auto used = goBack.use(BOOK_PATH);
  ASSERT_TRUE(used.has_value());
  EXPECT_EQ(used->pageNumber, 9);
}
