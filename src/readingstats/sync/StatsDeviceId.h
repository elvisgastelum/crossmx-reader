#pragma once

#if CROSSMX_READING_STATS

#include <string>

// Device id for the per-device stats snapshots (counters/global, counters/books): the factory MAC
// as 12 uppercase hex digits, so two readers on one account never overwrite each other.
// Session uploads keep KOReaderSyncClient::DEVICE_ID; changing theirs would split stored sessions.
namespace statsDeviceId {
constexpr size_t LENGTH = 12;
std::string get();
}  // namespace statsDeviceId

#endif
