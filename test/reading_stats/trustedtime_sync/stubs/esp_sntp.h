// Host stub for ESP-IDF SNTP. sntp_get_sync_status() copies the pinned framework: it returns
// COMPLETED once and then sets the status back to RESET (esp-idf v5.5.5,
// components/lwip/apps/sntp/sntp.c:82-95), so a second read sees RESET.
#pragma once
#include <Arduino.h>

constexpr int SNTP_SYNC_STATUS_RESET = 0;
constexpr int SNTP_SYNC_STATUS_COMPLETED = 1;

namespace fake_sntp {
inline int status = SNTP_SYNC_STATUS_RESET;
// The fake clock tick at which a sync finishes; the maximum value means never.
inline unsigned long completeAt = ~0UL;
inline int reads = 0;
}  // namespace fake_sntp

inline bool esp_sntp_enabled() { return false; }
inline void sntp_set_time_sync_notification_cb(void (*)(timeval*)) {}
inline int sntp_get_sync_status() {
  ++fake_sntp::reads;
  if (fake_sntp::status != SNTP_SYNC_STATUS_COMPLETED && fake_arduino::ticks >= fake_sntp::completeAt) {
    fake_sntp::status = SNTP_SYNC_STATUS_COMPLETED;
    fake_sntp::completeAt = ~0UL;
  }
  const int result = fake_sntp::status;
  if (result == SNTP_SYNC_STATUS_COMPLETED) fake_sntp::status = SNTP_SYNC_STATUS_RESET;
  return result;
}
