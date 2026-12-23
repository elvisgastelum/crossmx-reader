#pragma once
#include "readingstats/sync/StatsPull.h"
#include "readingstats/sync/StatsUploader.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncRequest.h"

// One whole statistics sync, as the up and down steps of the shared sync process send it (StatsSteps.cpp): the probe,
// the sessions, the changed snapshots, then the GETs. For tests that need a cache a real download wrote.
inline StatsPull::State refreshStats(SyncRequest& sync) {
  constexpr auto MODE = StatsSyncClient::Mode::REFRESH;
  const StatsPull::State offer = StatsPull::probe(sync);
  if (offer == StatsPull::State::OK) {
    readingSessionLog::upload(sync);
    StatsSyncClient client(sync, true, MODE);
    StatsUploader::upload(sync, client);
  }
  return StatsPull::download(sync, MODE, offer, nullptr);
}
