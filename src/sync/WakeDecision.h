#pragma once

#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4  // crossmx: reading-stats

#include <KOReaderSyncClient.h>
#include <ProgressComparison.h>

#include <cstdint>

#include "readingstats/sync/SeenRecords.h"

// What the sync at wake does with the server's progress record. Sync Behavior changes only the case of a further
// server record that this device has not handled yet.
namespace wakeSync {

enum class Action : uint8_t {
  KEEP,      // keep the page, upload nothing
  UPLOAD,    // send the local page
  REMEMBER,  // the same page on both sides: only store the record as handled
  MOVE,      // take the server's page over
  ASK        // let the user choose
};

// comparison and seen count only when result is OK. finished: the book was read to its end here, and no page is
// further than that.
constexpr Action decide(const KOReaderSyncClient::Error result, const ProgressComparison comparison,
                        const bool finished, const seenRecords::Match seen, const bool smart) {
  if (result == KOReaderSyncClient::NOT_FOUND) return Action::UPLOAD;
  if (result != KOReaderSyncClient::OK) return Action::KEEP;
  switch (comparison) {
    case ProgressComparison::LocalAhead:
      return Action::UPLOAD;
    case ProgressComparison::Synchronized:
      return Action::REMEMBER;
    case ProgressComparison::RemoteAhead:
      if (finished || seen == seenRecords::Match::SAME) return Action::KEEP;
      // With no stored record the further page can be this device's own old upload, so Smart Sync asks once too.
      return smart && seen == seenRecords::Match::DIFFERENT ? Action::MOVE : Action::ASK;
    case ProgressComparison::Unknown:
      break;
  }
  return Action::KEEP;
}

}  // namespace wakeSync

#endif
