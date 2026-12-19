#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "StatsSyncClient.h"

class SyncRequest;

// Uploads this device's global and per-book stats snapshots to CrossPoint Sync
// (docs/API.md, "Reading stats", at crosspoint-sync e1049f8f). Only the
// reset-aware counters/* URLs are used; the legacy /stats/global and /stats/books
// write URLs are never called, also not after a 404.
//
// Data comes from StatsCache, brought up to date first. A snapshot is sent only
// when its fingerprint differs from the one UploadState holds for the last
// acknowledged upload, so a sync without new reading sends no stats request.
//
// Per-book "dow" and "daily" are not in the cache: they come from one pass over
// the session log for the books of each batch. Items carry the document hash and
// the title from the log, never a file path. "eta" is 0 (unknown: the log holds no
// page total), and "start_manual"/"finish_manual" are false.
//
// Heap: StatsCache::update()'s block, then the cache Summary (about 4.5 KB) for the
// global snapshot, then one block of about 9 KB per book batch, plus 480 bytes of
// book acknowledgements. Each block is freed before its PUT, so the TLS handshake
// finds the heap as SyncRequest::ready() checked it. Bodies are written into
// SyncRequest's buffer.
namespace StatsUploader {

constexpr char GLOBAL_PATH[] = "/api/v1/stats/counters/global";
constexpr char BOOKS_PATH[] = "/api/v1/stats/counters/books";
// The stats_v5 snapshot shape that docs/API.md shows.
constexpr uint8_t SNAPSHOT_V = 5;
constexpr char DEVICE_NAME[] = "CrossPoint";
// docs/API.md "Limits": per-book stats PUT and daily entries per item.
constexpr size_t MAX_BATCH = 20;
constexpr size_t MAX_DAILY = 20;
// Book batches per sync, so a first upload of a long history spreads over syncs.
constexpr size_t MAX_BOOK_BATCHES = 3;

// For callers that ran their own extensions gate. client decides what is sent
// and how a 404 is remembered (see StatsSyncClient); with Mode::REFRESH it also
// retries endpoints marked unsupported. Returns OK when every changed snapshot
// was acknowledged or nothing needed sending; otherwise the outcome of the first
// request that failed, or TRANSIENT for a local failure (cache, state file or
// memory). UNSUPPORTED skips that endpoint only. today: StatsMath::today().
StatsSyncClient::Outcome upload(SyncRequest& sync, StatsSyncClient& client, int32_t today);
// Same, with today from the time state (trusted or estimated; NO_DAY while never synced).
StatsSyncClient::Outcome upload(SyncRequest& sync, StatsSyncClient& client);

// The sync hook: runs after readingSessionLog::upload once the extensions probe
// offered them, on sleep sync and manual sync alike. Uses Mode::SLEEP: an
// endpoint marked unsupported is skipped without building its snapshot, and
// stays skipped until a caller of upload() with Mode::REFRESH clears the mark.
// A manual sync then runs StatsPull::refresh, which uploads again with
// Mode::REFRESH (see StatsNetSession::afterSessions).
void uploadAfterSessions(SyncRequest& sync);

}  // namespace StatsUploader

#endif
