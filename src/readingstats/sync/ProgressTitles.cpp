#if CROSSMX_READING_STATS

#include "ProgressTitles.h"

#include <Logging.h>
#include <Memory.h>

#include <cstring>
#include <memory>

#include "readingstats/StatsMerge.h"

namespace {
using Outcome = StatsSyncClient::Outcome;
using statsParsers::BookTitle;

static_assert(StatsMerge::MAX_SERVER_BOOKS <= 32, "the books are bits of a uint32_t");

struct Untitled {
  StatsMerge::ServerBooks* server;
  uint32_t books;  // bit N: server->books[N]
};

// The finished books without a title, as the merged screens list them. count receives how many; nullptr when none.
std::unique_ptr<BookTitle[]> wantedBooks(size_t& count) {
  count = 0;
  const auto server = makeUniqueNoThrow<StatsMerge::ServerBooks>();
  if (!server || !StatsMerge::loadServerBooks(*server)) return nullptr;
  Untitled untitled{server.get(), 0};
  const bool read = StatsMerge::forEachFinished(
      server.get(),
      [](const StatsMerge::MergedBook& merged, uint32_t, void* context) {
        auto& out = *static_cast<Untitled*>(context);
        if (merged.book.title[0] != '\0') return;
        // A book of this device alone has no progress on the server.
        const StatsMerge::ServerBook* entry = StatsMerge::find(*out.server, merged.book.doc);
        if (entry) out.books |= uint32_t{1} << (entry - out.server->books);
      },
      &untitled);
  if (!read || untitled.books == 0) return nullptr;
  auto wanted = makeUniqueNoThrow<BookTitle[]>(__builtin_popcount(untitled.books));
  if (!wanted) {
    LOG_ERR("RSP", "No memory for the title lookup");
    return nullptr;
  }
  for (size_t i = 0; i < server->count; i++) {
    if (!((untitled.books >> i) & 1u)) continue;
    std::memcpy(wanted[count++].document, server->books[i].document, sizeof(wanted[0].document));
  }
  return wanted;
}
}  // namespace

void progressTitles::fetch(SyncRequest& sync, const StatsSyncClient::Mode mode, const StatsPull::CutFn cut) {
  size_t count = 0;
  const auto wanted = wantedBooks(count);
  if (!wanted) return;

  StatsSyncClient client(sync, true, mode);
  char cursor[statsParsers::CURSOR_SIZE] = "";
  uint32_t pending = UINT32_MAX >> (32 - count);
  Outcome outcome = Outcome::OK;
  uint8_t pages = 0;
  do {
    if (cut && cut()) break;
    outcome = statsParsers::fetchProgressTitles(client, cursor, wanted.get(), count, pending);
    pages++;
  } while (outcome == Outcome::OK && pending != 0 && cursor[0] != '\0' && pages < PROGRESS_TITLES_MAX_PAGES);

  size_t found = 0;
  for (size_t i = 0; i < count; i++) found += wanted[i].title[0] != '\0' ? 1 : 0;
  LOG_INF("RSP", "Title lookup: outcome=%d pages=%u wanted=%u found=%u", static_cast<int>(outcome), pages,
          static_cast<unsigned>(count), static_cast<unsigned>(found));
  if (found > 0 && !StatsPull::saveBookTitles(wanted.get(), count)) LOG_ERR("RSP", "Could not store the titles found");
}

#endif
