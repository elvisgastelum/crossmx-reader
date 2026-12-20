// Host stub for ESP-IDF SNTP: counts reads, which only the NTP path makes.
#pragma once

constexpr int SNTP_SYNC_STATUS_COMPLETED = 1;

namespace fake_sntp {
inline int reads = 0;
}  // namespace fake_sntp

inline int sntp_get_sync_status() {
  ++fake_sntp::reads;
  return SNTP_SYNC_STATUS_COMPLETED;
}
