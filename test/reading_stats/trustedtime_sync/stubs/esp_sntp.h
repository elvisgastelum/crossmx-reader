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

// Host settimeofday: records the call instead of moving the clock of whatever machine runs the test
// (the macro comes after <sys/time.h>, which Arduino.h includes).
namespace fake_clock {
inline int sets = 0;
inline long lastSeconds = 0;
}  // namespace fake_clock
inline int fake_settimeofday(const timeval* tv, const void*) {
  ++fake_clock::sets;
  fake_clock::lastSeconds = static_cast<long>(tv->tv_sec);
  return 0;
}
#define settimeofday fake_settimeofday

inline void sntp_set_sync_status(int status) { fake_sntp::status = status; }
// The weak function of the pinned framework, replaced by src/readingstats/time/SntpStep.cpp when linked.
void sntp_sync_time(struct timeval* tv);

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
