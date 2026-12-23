#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "StatsPull.h"

// Titles for finished books that have progress on the server but no title in any device's book rows. They come from
// GET /api/v1/progress (crosspoint-sync docs/API.md), which lists every synced document, newest progress first.

// Items per GET. The server allows 500; the body cap leaves an item with its catalog fields almost 2 KB.
constexpr uint8_t PROGRESS_TITLES_LIMIT = 16;
// Pages per run: the 64 books read last, twice what the merged screens can show.
constexpr uint8_t PROGRESS_TITLES_MAX_PAGES = 4;
// Largest body read, below the 32 KB transport buffer. A longer one ends the lookup.
constexpr size_t PROGRESS_TITLES_MAX_BODY = 32 * 1024 - 1;
// Heap for one parsed page: the filter keeps document, title, author and next only, 768 bytes an item on average.
constexpr size_t PROGRESS_TITLES_MAX_HEAP = 12 * 1024;

namespace progressTitles {

// Looks up the finished books that every screen would call "Untitled book" and stores the titles found in the
// StatsPull cache. Call it after a download that ended OK, with the same sync. Sends nothing when each finished book
// has a title, or when the screens show this device only (StatsMerge::loadServerBooks). Stops when every wanted book
// was listed, at the last page, after PROGRESS_TITLES_MAX_PAGES pages, when cut (may be null) says so, or at the
// first answer that is not usable: a 404 of an older server, a 403 for the cursor, an error. What was found until
// then is stored. A book without a title there stays untitled, and the next run asks again.
//
// Heap: first the blocks of StatsMerge::loadServerBooks (about 13 KB), freed before any request. Then one block of
// 172 bytes (statsParsers::BookTitle) for each wanted book, at most StatsMerge::MAX_SERVER_BOOKS (32) of them or
// 5.5 KB, with at most PROGRESS_TITLES_MAX_HEAP for the page being parsed. No list of the other documents is kept.
void fetch(SyncRequest& sync, StatsSyncClient::Mode mode, StatsPull::CutFn cut);

}  // namespace progressTitles

#endif
