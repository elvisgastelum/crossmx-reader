#include <CredentialIntegrity.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "PendingPosition.h"
#include "UploadState.h"
#include "sync/ReadingSessionLog.h"

namespace pp = pendingPosition;
using pp::Leave;
using pp::Move;
using pp::RemotePosition;

namespace {

const std::string BOOK = "0123456789abcdef0123456789abcdef";
const std::string OTHER = "fedcba9876543210fedcba9876543210";
const std::string REMOTE_DOC = "00112233445566778899aabbccddeeff";  // the record's own id
const std::string PROGRESS = "/body/DocFragment[3]/body/p[2]";
constexpr int64_t TS = 1780000000;

RemotePosition remote(const float percentage = 0.5f, const std::string& progress = PROGRESS) {
  return {REMOTE_DOC, progress, percentage, TS, pp::PageHints{4, 11, 30, 6}};
}

Move move(const uint16_t page = 7, const std::optional<uint32_t> offset = 1234u) {
  return {3, page, 20, offset, 0.38f, 0.61f};
}

// What the store gives back for a book: what was kept and what was moved.
struct State {
  std::optional<RemotePosition> remote;
  std::optional<Move> move;
};

State stateOf(const std::string& book) {
  State state;
  RemotePosition r;
  Move m;
  if (pp::loadRemote(book, r)) state.remote = r;
  if (pp::loadMove(book, m)) state.move = m;
  return state;
}

bool sameMove(const Move& a, const Move& b) {
  return a.spineIndex == b.spineIndex && a.pageNumber == b.pageNumber && a.pageCount == b.pageCount &&
         a.visibleTextOffset == b.visibleTextOffset && a.oldPercentage == b.oldPercentage &&
         a.newPercentage == b.newPercentage;
}

bool sameState(const State& a, const State& b) {
  return a.remote == b.remote && a.move.has_value() == b.move.has_value() && (!a.move || sameMove(*a.move, *b.move));
}

std::string file() { return fake::contents(pp::PATH); }

// The stored file with the given version and a CRC that matches.
std::string withVersion(std::string bytes, const uint8_t version) {
  bytes[0] = static_cast<char>(version);
  const uint32_t crc = credential_integrity::crc32(std::string_view(bytes.data(), bytes.size() - 4));
  for (size_t i = 0; i < 4; ++i) bytes[bytes.size() - 4 + i] = static_cast<char>(crc >> (8 * i));
  return bytes;
}

class PendingPositionTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::resetCut();
  }
  void TearDown() override {
    fake::resetCut();
    fake::reset();
  }
};

TEST_F(PendingPositionTest, KeepsARemotePositionInOneFixedSizeFile) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));

  const std::string bytes = file();
  ASSERT_EQ(bytes.size(), pp::FILE_SIZE);
  EXPECT_EQ(bytes[0], pp::VERSION);
  EXPECT_EQ(bytes[1], 0x19);
  EXPECT_EQ(bytes.substr(4, 32), BOOK);
  EXPECT_EQ(bytes.substr(36, 32), REMOTE_DOC);
  EXPECT_EQ(std::string(bytes.c_str() + 80), PROGRESS);
  EXPECT_EQ(withVersion(bytes, pp::VERSION), bytes);
  EXPECT_FALSE(Storage.exists(pp::TEMP_PATH));
  EXPECT_FALSE(Storage.exists(pp::BACKUP_PATH));

  RemotePosition out;
  ASSERT_TRUE(pp::loadRemote(BOOK, out));
  EXPECT_EQ(out, remote());
  Move none;
  EXPECT_FALSE(pp::loadMove(BOOK, none));
}

TEST_F(PendingPositionTest, LatestRemoteWinsAndAnIdenticalOneWritesNothing) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote(0.5f, PROGRESS + "/a longer position")));
  ASSERT_TRUE(pp::keepRemote(BOOK, remote(0.7f, "/body/p[9]")));
  RemotePosition out;
  ASSERT_TRUE(pp::loadRemote(BOOK, out));
  EXPECT_EQ(out, remote(0.7f, "/body/p[9]"));

  fake::resetCut();
  EXPECT_TRUE(pp::keepRemote(BOOK, remote(0.7f, "/body/p[9]")));
  EXPECT_EQ(fake::mutations, 0);
}

TEST_F(PendingPositionTest, KeepsThePageHintsOfTheRemotePosition) {
  RemotePosition position = remote();
  for (const auto& hints : {std::optional(pp::PageHints{4, 11, 30, 6}), std::optional(pp::PageHints{4, 11, 30, {}}),
                            std::optional<pp::PageHints>()}) {
    position.hints = hints;
    ASSERT_TRUE(pp::keepRemote(BOOK, position));
    RemotePosition out = remote();
    ASSERT_TRUE(pp::loadRemote(BOOK, out));
    EXPECT_EQ(out, position);
  }
  EXPECT_EQ(file().substr(336, 8), std::string(8, '\0'));
}

TEST_F(PendingPositionTest, RefusesWhatDoesNotFitAndKeepsThePreviousState) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  const std::string before = file();

  EXPECT_FALSE(pp::keepRemote(BOOK, remote(0.9f, std::string(pp::MAX_PROGRESS + 1, 'x'))));
  EXPECT_FALSE(pp::keepRemote(BOOK, remote(0.9f, std::string("a\0b", 3))));
  EXPECT_FALSE(pp::keepRemote("abc", remote()));
  RemotePosition badDocument = remote();
  badDocument.document.pop_back();
  EXPECT_FALSE(pp::keepRemote(BOOK, badDocument));
  EXPECT_FALSE(pp::recordMove(BOOK + "0", move()));
  EXPECT_EQ(file(), before);

  const RemotePosition longest = remote(0.9f, std::string(pp::MAX_PROGRESS, 'x'));
  ASSERT_TRUE(pp::keepRemote(BOOK, longest));
  RemotePosition out;
  ASSERT_TRUE(pp::loadRemote(BOOK, out));
  EXPECT_EQ(out, longest);
}

TEST_F(PendingPositionTest, StoresPercentagesInRange) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote(std::numeric_limits<float>::quiet_NaN())));
  RemotePosition out;
  ASSERT_TRUE(pp::loadRemote(BOOK, out));
  EXPECT_EQ(out.percentage, 0.0f);

  Move wild = move();
  wild.oldPercentage = -1.0f;
  wild.newPercentage = 7.0f;
  ASSERT_TRUE(pp::recordMove(BOOK, wild));
  Move loaded;
  ASSERT_TRUE(pp::loadMove(BOOK, loaded));
  EXPECT_EQ(loaded.oldPercentage, 0.0f);
  EXPECT_EQ(loaded.newPercentage, 1.0f);
}

TEST_F(PendingPositionTest, RecordsAMoveWithOldAndNewPercent) {
  for (const auto offset : {std::optional<uint32_t>(1234u), std::optional<uint32_t>(0u), std::optional<uint32_t>()}) {
    ASSERT_TRUE(pp::recordMove(BOOK, move(7, offset)));
    Move out;
    ASSERT_TRUE(pp::loadMove(BOOK, out));
    EXPECT_TRUE(sameMove(out, move(7, offset)));
  }
}

TEST_F(PendingPositionTest, ANewerMoveReplacesTheOlderAndRestartsThePageCount) {
  ASSERT_TRUE(pp::recordMove(BOOK, move(7)));
  EXPECT_TRUE(pp::pageRead(BOOK));
  ASSERT_TRUE(pp::recordMove(BOOK, move(9, std::nullopt)));

  Move out;
  ASSERT_TRUE(pp::loadMove(BOOK, out));
  EXPECT_TRUE(sameMove(out, move(9, std::nullopt)));
  EXPECT_TRUE(pp::pageRead(BOOK));
  EXPECT_FALSE(pp::pageRead(BOOK));
}

TEST_F(PendingPositionTest, AMoveClearsTheRemoteAndARemoteKeepsTheMove) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_FALSE(stateOf(BOOK).remote);
  EXPECT_EQ(file().substr(36, 308), std::string(308, '\0'));

  ASSERT_TRUE(pp::keepRemote(BOOK, remote(0.8f)));
  const State state = stateOf(BOOK);
  EXPECT_EQ(state.remote, remote(0.8f));
  ASSERT_TRUE(state.move);
  EXPECT_TRUE(sameMove(*state.move, move()));
}

TEST_F(PendingPositionTest, HoldsOneBook) {
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  const std::string before = file();

  fake::resetCut();
  EXPECT_FALSE(stateOf(OTHER).remote);
  EXPECT_FALSE(stateOf(OTHER).move);
  EXPECT_TRUE(pp::clearRemote(OTHER));
  EXPECT_TRUE(pp::moveUsed(OTHER));
  EXPECT_FALSE(pp::pageRead(OTHER));
  EXPECT_TRUE(pp::bookLeft(OTHER, Leave::HOME));
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_EQ(file(), before);

  ASSERT_TRUE(pp::keepRemote(OTHER, remote(0.2f)));
  EXPECT_EQ(stateOf(OTHER).remote, remote(0.2f));
  EXPECT_FALSE(stateOf(OTHER).move);
  EXPECT_FALSE(stateOf(BOOK).remote);
  EXPECT_FALSE(stateOf(BOOK).move);

  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_FALSE(stateOf(OTHER).remote);
}

TEST_F(PendingPositionTest, GoBackEndsWhenUsedOrTheBookIsClosed) {
  const std::function<bool()> endings[] = {[] { return pp::moveUsed(BOOK); },
                                           [] { return pp::bookLeft(BOOK, Leave::HOME); },
                                           [] { return pp::bookLeft(BOOK, Leave::OTHER_BOOK); }};
  for (const auto& end : endings) {
    ASSERT_TRUE(pp::recordMove(BOOK, move()));
    ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
    EXPECT_TRUE(end());
    EXPECT_FALSE(stateOf(BOOK).move);
    EXPECT_EQ(stateOf(BOOK).remote, remote());  // a kept remote stays
    EXPECT_EQ(file().substr(344, 20), std::string(20, '\0'));
    ASSERT_TRUE(pp::clearRemote(BOOK));
    EXPECT_FALSE(Storage.exists(pp::PATH));
  }
}

TEST_F(PendingPositionTest, GoBackEndsAfterTwoPagesAlsoAcrossASleep) {
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_TRUE(pp::pageRead(BOOK));
  EXPECT_TRUE(stateOf(BOOK).move);

  fake::resetCut();
  EXPECT_TRUE(pp::bookLeft(BOOK, Leave::SLEEP));
  EXPECT_EQ(fake::mutations, 0);
  EXPECT_TRUE(stateOf(BOOK).move);

  EXPECT_FALSE(pp::pageRead(BOOK));
  EXPECT_FALSE(stateOf(BOOK).move);
  EXPECT_FALSE(Storage.exists(pp::PATH));
  EXPECT_FALSE(pp::pageRead(BOOK));
}

TEST_F(PendingPositionTest, PageReadKeepsGoBackWhileStorageFails) {
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  EXPECT_TRUE(pp::pageRead(BOOK));
  fake::failWrite = 0;
  EXPECT_TRUE(pp::pageRead(BOOK));
  EXPECT_TRUE(stateOf(BOOK).move);
  EXPECT_FALSE(pp::pageRead(BOOK));
  EXPECT_EQ(stateOf(BOOK).remote, remote());
}

TEST_F(PendingPositionTest, IgnoresAndRemovesADamagedOrOtherVersionFile) {
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  const std::string good = file();

  std::vector<std::string> bad;
  for (size_t length = 0; length < good.size(); ++length) bad.push_back(good.substr(0, length));
  bad.push_back(good + '\0');
  for (size_t i = 0; i < good.size(); ++i) {
    std::string flipped = good;
    flipped[i] = static_cast<char>(flipped[i] ^ 0x40);
    bad.push_back(flipped);
  }
  bad.push_back(withVersion(good, 0));
  bad.push_back(withVersion(good, pp::VERSION + 1));
  // Intact checksum, impossible content: no part, an unknown flag, a text offset without a move, hints
  // without a remote, a paragraph without hints, unterminated progress.
  for (const char flags : {'\x00', '\x20', '\x05', '\x0A', '\x11'}) {
    std::string wrong = good;
    wrong[1] = flags;
    bad.push_back(withVersion(wrong, pp::VERSION));
  }
  std::string unterminated = good;
  unterminated.replace(80, pp::MAX_PROGRESS + 1, pp::MAX_PROGRESS + 1, 'x');
  bad.push_back(withVersion(unterminated, pp::VERSION));

  for (size_t i = 0; i < bad.size(); ++i) {
    SCOPED_TRACE(i);
    fake::reset();
    fake::add(pp::PATH, bad[i]);
    fake::add(pp::BACKUP_PATH, good);  // an older copy must not come back
    const State state = stateOf(BOOK);
    EXPECT_FALSE(state.remote);
    EXPECT_FALSE(state.move);
    EXPECT_FALSE(Storage.exists(pp::PATH));
    EXPECT_FALSE(Storage.exists(pp::BACKUP_PATH));

    fake::add(pp::PATH, bad[i]);
    EXPECT_TRUE(pp::keepRemote(BOOK, remote(0.3f)));
    EXPECT_EQ(stateOf(BOOK).remote, remote(0.3f));
    EXPECT_FALSE(stateOf(BOOK).move);
  }
}

TEST_F(PendingPositionTest, LeavesAFileItCannotOpenAlone) {
  fake::files[pp::PATH] = nullptr;
  EXPECT_FALSE(stateOf(BOOK).remote);
  EXPECT_FALSE(pp::keepRemote(BOOK, remote()));
  EXPECT_FALSE(pp::recordMove(BOOK, move()));
  EXPECT_FALSE(pp::clearRemote(BOOK));
  EXPECT_FALSE(pp::moveUsed(BOOK));
  EXPECT_FALSE(pp::bookLeft(BOOK, Leave::HOME));
  EXPECT_TRUE(pp::pageRead(BOOK));
  EXPECT_TRUE(Storage.exists(pp::PATH));
  EXPECT_FALSE(Storage.exists(pp::TEMP_PATH));
}

TEST_F(PendingPositionTest, AFailedWriteLeavesThePreviousFile) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  const std::string before = file();
  for (int* failure : {&fake::shortWrite, &fake::failWrite}) {
    *failure = failure == &fake::shortWrite ? 100 : 0;
    EXPECT_FALSE(pp::keepRemote(BOOK, remote(0.9f)));
    EXPECT_EQ(file(), before);
    EXPECT_FALSE(Storage.exists(pp::TEMP_PATH));
  }
}

TEST_F(PendingPositionTest, APowerCutLeavesTheOldOrTheNewState) {
  struct Case {
    std::function<void()> seed;
    std::function<bool()> operation;
  };
  const Case cases[] = {
      {[] { pp::keepRemote(BOOK, remote()); }, [] { return pp::keepRemote(BOOK, remote(0.9f)); }},
      {[] { pp::keepRemote(BOOK, remote()); }, [] { return pp::recordMove(BOOK, move()); }},
      {[] { pp::recordMove(BOOK, move()); }, [] { return pp::moveUsed(BOOK); }},  // empties the file
  };
  for (size_t c = 0; c < std::size(cases); ++c) {
    for (const bool staleBackup : {false, true}) {
      // The file before the operation, with an older copy left beside it when staleBackup is set.
      const auto prepare = [&] {
        fake::reset();
        fake::resetCut();
        pp::keepRemote(BOOK, remote(0.1f, "/body/older"));
        const std::string older = file();
        fake::reset();
        cases[c].seed();
        if (staleBackup) fake::add(pp::BACKUP_PATH, older);
      };
      prepare();
      const State before = stateOf(BOOK);
      fake::resetCut();
      ASSERT_TRUE(cases[c].operation());
      const int steps = fake::mutations;
      const State after = stateOf(BOOK);
      ASSERT_FALSE(sameState(before, after));

      for (const bool half : {false, true}) {
        for (int cut = 0; cut <= steps; ++cut) {
          SCOPED_TRACE(testing::Message()
                       << "case " << c << " stale " << staleBackup << " cut " << cut << " half " << half);
          prepare();
          fake::resetCut();
          fake::cutAfter = cut;
          fake::cutHalf = half;
          cases[c].operation();
          fake::resetCut();
          const State now = stateOf(BOOK);
          EXPECT_TRUE(sameState(now, before) || sameState(now, after));
          ASSERT_TRUE(cases[c].operation());
          EXPECT_TRUE(sameState(stateOf(BOOK), after));
        }
      }
    }
  }
}

TEST_F(PendingPositionTest, ReadsTheBackupWhenItIsAlone) {
  ASSERT_TRUE(pp::keepRemote(BOOK, remote()));
  ASSERT_TRUE(Storage.rename(pp::PATH, pp::BACKUP_PATH));
  EXPECT_EQ(stateOf(BOOK).remote, remote());
  ASSERT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_TRUE(Storage.exists(pp::PATH));
  EXPECT_FALSE(Storage.exists(pp::BACKUP_PATH));
}

TEST_F(PendingPositionTest, NeverTouchesTheSessionLogOrTheUploadState) {
  const char* const LOG_PATH = "/.crosspoint/reading_sessions.jsonl";
  ASSERT_TRUE(readingSessionLog::append(BOOK, "/books/a.epub", "A", TS, false, 60, 100, 200));
  UploadState upload;
  ASSERT_TRUE(upload.create("account"));
  char idBefore[UploadState::COUNTER_ID_HEX + 1];
  upload.counterIdHex(idBefore);
  const std::string log = fake::contents(LOG_PATH);
  const std::string state = fake::contents(UploadState::PATH);
  ASSERT_FALSE(log.empty());
  ASSERT_FALSE(state.empty());

  RemotePosition r;
  Move m;
  EXPECT_TRUE(pp::keepRemote(BOOK, remote()));
  EXPECT_TRUE(pp::loadRemote(BOOK, r));
  EXPECT_TRUE(pp::clearRemote(BOOK));
  EXPECT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_TRUE(pp::loadMove(BOOK, m));
  EXPECT_TRUE(pp::bookLeft(BOOK, Leave::SLEEP));
  EXPECT_TRUE(pp::pageRead(BOOK));
  EXPECT_FALSE(pp::pageRead(BOOK));
  EXPECT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_TRUE(pp::moveUsed(BOOK));
  EXPECT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_TRUE(pp::bookLeft(BOOK, Leave::HOME));
  EXPECT_TRUE(pp::recordMove(BOOK, move()));
  EXPECT_TRUE(pp::bookLeft(BOOK, Leave::OTHER_BOOK));
  EXPECT_TRUE(pp::keepRemote(OTHER, remote()));
  fake::add(pp::PATH, "damaged");
  EXPECT_FALSE(pp::loadRemote(BOOK, r));
  EXPECT_FALSE(Storage.exists(pp::PATH));

  EXPECT_EQ(fake::contents(LOG_PATH), log);
  EXPECT_EQ(fake::contents(UploadState::PATH), state);
  UploadState reloaded;
  ASSERT_EQ(reloaded.load("account"), UploadState::Load::READY);
  char idAfter[UploadState::COUNTER_ID_HEX + 1];
  reloaded.counterIdHex(idAfter);
  EXPECT_STREQ(idAfter, idBefore);
}

}  // namespace
