// The question kept by an earlier wake, asked when its book opens (SV2-28): KeptQuestion as the reader uses it. The
// kept record is written with the pending-position API. Real: KeptQuestion, PositionQuestion, AskBox, WakeSync,
// SyncEngine, PendingPosition, SeenRecords and GoBack. The radio is off with no saved network, and any request fails
// the test.
#include <Arduino.h>
#include <Epub.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <KOReaderCredentialStore.h>
#include <KOReaderDocumentId.h>
#include <ProgressMapper.h>
#include <SecureHttpClient.h>
#include <WiFi.h>
#include <gtest/gtest.h>
#include <stdlib.h>
#include <time.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "WifiCredentialStore.h"
#include "activities/RenderLock.h"
#include "clippings/ClippingSync.h"
#include "components/UITheme.h"
#include "readingstats/LocalStats.h"
#include "readingstats/sync/GoBack.h"
#include "readingstats/sync/PendingPosition.h"
#include "readingstats/sync/SeenRecords.h"
#include "readingstats/sync/StatsPull.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/ui/KeptQuestion.h"
#include "sync/BookmarkSync.h"

namespace {
constexpr int64_t kReadAt = 1781475240;  // 2026-06-14 22:14 UTC
const std::string BOOK = "/books/a.epub";
const std::string DOCUMENT = "0123456789abcdef0123456789abcdef";
const std::string OTHER_DOCUMENT = "ffffffffffffffffffffffffffffffff";
localStats::Today today;
}  // namespace

// Link-level fakes. Each has the signature of the real function.
localStats::Today localStats::today() { return ::today; }
sleepPolicy::Board clockPolicy::board() { return sleepPolicy::Board::X4; }
std::string KOReaderDocumentId::calculate(const std::string&) { return DOCUMENT; }
std::string KOReaderDocumentId::calculateFromFilename(const std::string&) { return DOCUMENT; }
SavedProgressPosition ProgressMapper::toSavedProgress(const std::shared_ptr<Epub>&, const CrossPointPosition&) {
  return {"/body/DocFragment[4]/body/p[1]", 0.38f};
}
CrossPointPosition ProgressMapper::toCrossPoint(const std::shared_ptr<Epub>&, const SavedProgressPosition&,
                                                GfxRenderer&, int, int, int) {
  CrossPointPosition position{5, 3, 12};
  position.hasResolvedSpineIndex = true;
  position.hasMappedPage = true;
  return position;
}
std::optional<CrossPointPosition> ProgressMapper::fromRichPosition(const std::shared_ptr<Epub>&,
                                                                   const KOReaderRichPosition&, GfxRenderer&, bool) {
  return std::nullopt;
}
StatsPull::State StatsPull::refresh(SyncRequest&) {
  ADD_FAILURE() << "no statistics here";
  return StatsPull::State::OK;
}
bool clippingSync::run(SyncRequest&, const std::string&, const std::string&) { return false; }
bool bookmarkSync::run(SyncRequest&, const std::string&, const std::string&) { return false; }

namespace {

using readingstats::KeptQuestion;
using Answer = readingstats::AskBox::Answer;
using Button = MappedInputManager::Button;

const std::string OLD_PAGE("\x03\0\x07\0\x14\0", 6);  // spine 3, page 7 of 20
const std::string NEW_PAGE("\x05\0\x03\0\0\0", 6);    // spine 5, page 3

class PendingQuestionTest : public ::testing::Test {
 protected:
  GfxRenderer screen{480, 800};

  void SetUp() override {
    setenv("TZ", "UTC0", 1);
    tzset();
    I18N.setLanguage(Language::EN);
    fake::reset();
    fake::resetCut();
    fake_wifi::reset();
    fake_store::saved.clear();
    fakehttp::reset();
    fakehttp::onRequest = [](const fakehttp::Request& request) { ADD_FAILURE() << "a request: " << request.url; };
    syncCredentials = SyncCredentials{};
    setSmart(false);
    fake_epub::reset();
    fake_arduino::ticks = 100000;
    fake_lock::held = 0;
    SETTINGS.clockFormat = 0;
    today = {StatsMath::today(kReadAt) + 1, timeState::State::Trusted};
    fake::add(fake_epub::cachePath + "/progress.bin", OLD_PAGE);
  }
  void TearDown() override {
    EXPECT_EQ(WiFi.getMode(), WIFI_MODE_NULL);
    EXPECT_TRUE(fakehttp::requests.empty());
    EXPECT_EQ(fake_lock::held, 0);
    I18N.setLanguage(Language::EN);
    fakehttp::reset();
  }

  static void setSmart(const bool smart) {
    syncCredentials.syncBehavior = smart ? KOReaderSyncBehavior::SMART : KOReaderSyncBehavior::ASK_EVERY_TIME;
  }
  static pendingPosition::RemotePosition remote(const std::string& document = DOCUMENT) {
    return {.document = document, .progress = "x", .percentage = 0.44f, .timestamp = kReadAt};
  }
  static void keep(const std::string& book = DOCUMENT) { ASSERT_TRUE(pendingPosition::keepRemote(book, remote(book))); }
  static bool isKept(const std::string& book = DOCUMENT) {
    pendingPosition::RemotePosition out;
    return pendingPosition::loadRemote(book, out);
  }
  static std::string page() { return fake::contents(fake_epub::cachePath + "/progress.bin"); }
  static std::string goBackLabel() {
    GoBack goBack;
    goBack.open(BOOK);
    return goBack.label() ? goBack.label() : "";
  }

  std::unique_ptr<KeptQuestion> open() { return KeptQuestion::atOpen(screen, BOOK); }
  std::vector<std::string> draw(KeptQuestion& question) {
    screen.clearScreen();
    question.box.render(screen, {});
    question.box.shown();
    std::vector<std::string> out;
    for (const auto& text : screen.texts) out.push_back(text.text);
    return out;
  }
  static Answer frame(KeptQuestion& question, const MappedInputManager& input = {}, const unsigned long after = 10) {
    fake_arduino::ticks += after;
    bool redraw = false;
    return question.box.handleInput(input, redraw);
  }
  // Until the box takes input.
  static void settle(KeptQuestion& question) {
    frame(question);
    frame(question, {}, 150);
  }
};

TEST_F(PendingQuestionTest, TheBookOpensWithTheBoxOfTheWakePageAndNoDeviceName) {
  keep();
  const auto question = open();
  ASSERT_TRUE(question);
  EXPECT_EQ(draw(*question),
            (std::vector<std::string>{"You read further", "Continue at 44%", "Last read yesterday, 22:14",
                                      "Stay at 38%", "Where you left it here"}));
  EXPECT_EQ(UITheme::getInstance().hints.size(), 4u);
  EXPECT_EQ(question->localPercent(), 38);
  EXPECT_EQ(page(), OLD_PAGE);
  EXPECT_TRUE(isKept()) << "no answer yet: a power cut loses nothing";
}

TEST_F(PendingQuestionTest, TheNoteFollowsTheClock) {
  keep();
  SETTINGS.clockFormat = 1;
  EXPECT_EQ(draw(*open())[2], "Last read yesterday, 10:14 PM");
  today.state = timeState::State::NeverSynced;
  EXPECT_EQ(draw(*open())[2], "Last read June 14, 2026") << "the day of an unset clock is not trusted";
}

TEST_F(PendingQuestionTest, ContinueMovesThePageOffersGoBackAndEndsTheQuestion) {
  keep();
  const auto question = open();
  ASSERT_TRUE(question);
  draw(*question);
  settle(*question);
  ASSERT_EQ(frame(*question, {.released = Button::Confirm}), Answer::CONTINUE);

  EXPECT_TRUE(question->answer(BOOK, true));

  EXPECT_EQ(page(), NEW_PAGE);
  EXPECT_EQ(goBackLabel(), "Go back to 38%");
  EXPECT_FALSE(isKept());
  EXPECT_FALSE(open()) << "not asked twice";
}

TEST_F(PendingQuestionTest, StayKeepsThePageAndEndsTheQuestionAlsoWhenTheRecordIsKeptAgain) {
  keep();
  const auto question = open();
  ASSERT_TRUE(question);
  draw(*question);
  settle(*question);
  ASSERT_EQ(frame(*question, {.released = Button::Back}), Answer::STAY);

  EXPECT_TRUE(question->answer(BOOK, false));

  EXPECT_EQ(page(), OLD_PAGE);
  EXPECT_EQ(goBackLabel(), "");
  EXPECT_FALSE(isKept());
  EXPECT_FALSE(open());

  keep();
  EXPECT_FALSE(open()) << "this record was answered";
  EXPECT_FALSE(isKept());
}

TEST_F(PendingQuestionTest, WithoutAnAnswerTheNextOpenAsksAgain) {
  keep();
  EXPECT_TRUE(open());
  EXPECT_TRUE(open());
  EXPECT_EQ(page(), OLD_PAGE);
}

TEST_F(PendingQuestionTest, AContinueThatCannotBeSavedLeavesThePageAndTheQuestion) {
  keep();
  const auto question = open();
  ASSERT_TRUE(question);
  fake::failWrite = 0;
  EXPECT_FALSE(question->answer(BOOK, true));
  fake::failWrite = -1;
  EXPECT_EQ(goBackLabel(), "");
  EXPECT_TRUE(isKept());
}

TEST_F(PendingQuestionTest, SmartSyncMovesWithoutABox) {
  setSmart(true);
  keep();
  EXPECT_FALSE(open());
  EXPECT_EQ(page(), NEW_PAGE);
  EXPECT_EQ(goBackLabel(), "Go back to 38%");
  EXPECT_FALSE(isKept());
}

TEST_F(PendingQuestionTest, TheRecordOfAnotherBookDoesNothingAndStays) {
  for (const bool smart : {false, true}) {
    SCOPED_TRACE(smart);
    setSmart(smart);
    keep(OTHER_DOCUMENT);
    EXPECT_FALSE(open());
    EXPECT_EQ(page(), OLD_PAGE);
    EXPECT_TRUE(isKept(OTHER_DOCUMENT));
    EXPECT_EQ(fake_epub::loadCalls, 0);
  }
}

TEST_F(PendingQuestionTest, NothingKeptOrNoAccountCostsNoBookLoad) {
  EXPECT_FALSE(open());
  keep();
  syncCredentials.credentials = false;
  EXPECT_FALSE(open());
  EXPECT_EQ(fake_epub::loadCalls, 0);
  EXPECT_TRUE(isKept());
}

TEST_F(PendingQuestionTest, APressFromBeforeTheBoxDoesNotAnswerIt) {
  keep();
  const auto question = open();
  ASSERT_TRUE(question);
  EXPECT_EQ(frame(*question, {.released = Button::Confirm}, 1000), Answer::NONE) << "not on the panel yet";
  EXPECT_EQ(frame(*question, {.released = Button::Confirm}, 1000), Answer::NONE);
  draw(*question);
  EXPECT_EQ(frame(*question, {.released = Button::Confirm}, 1000), Answer::NONE) << "the moment starts now";
  EXPECT_EQ(frame(*question, {.held = Button::Confirm}, 1000), Answer::NONE);
  EXPECT_EQ(frame(*question, {.powerHeld = true}, 1000), Answer::NONE);
  EXPECT_EQ(frame(*question, {.touchHeld = std::pair{10, 10}}, 1000), Answer::NONE);
  EXPECT_EQ(frame(*question, {.released = Button::Confirm}, 100), Answer::NONE);
  EXPECT_EQ(frame(*question, {}, 50), Answer::NONE);
  EXPECT_EQ(frame(*question, {.released = Button::Confirm}), Answer::CONTINUE);
}

TEST_F(PendingQuestionTest, TheBoxFitsBesideTheHintsAndFollowsTheOrientation) {
  keep();
  today.state = timeState::State::NeverSynced;  // the longest note
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    const auto question = open();
    ASSERT_TRUE(question);
    for (const auto& [width, height] : {std::pair{480, 800}, {800, 480}}) {
      SCOPED_TRACE(width);
      screen = GfxRenderer(width, height);
      question->layout(screen);
      EXPECT_EQ(draw(*question).size(), 5u);
      const Rect safe = UITheme::getInstance().getScreenSafeArea(screen, true, false);
      ASSERT_FALSE(screen.shapes.empty());
      const auto& box = screen.shapes[0];
      EXPECT_GE(box.x, safe.x);
      EXPECT_GE(box.y, safe.y);
      EXPECT_LE(box.x + box.width, safe.x + safe.width);
      EXPECT_LE(box.y + box.height, safe.y + safe.height);
      for (const auto& text : screen.texts) {
        EXPECT_GE(text.box.x, box.x) << text.text;
        EXPECT_LE(text.box.x + text.box.width, box.x + box.width) << text.text;
        EXPECT_LE(text.box.y + text.box.height, box.y + box.height) << text.text;
      }
    }
  }
}

}  // namespace
