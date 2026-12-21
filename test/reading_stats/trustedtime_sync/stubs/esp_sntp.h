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
inline bool enabled = false;           // esp_sntp_enabled()
inline int restarts = 0;               // sntp_restart() calls
inline unsigned long restartTick = 0;  // fake_arduino::ticks at the last restart
inline void (*onRestart)() = nullptr;  // runs inside sntp_restart(): a step landing mid-restart
}  // namespace fake_sntp

// Host settimeofday: records the call instead of moving the clock of whatever machine runs the test
// (the macro comes after <sys/time.h>, which Arduino.h includes).
namespace fake_clock {
inline int sets = 0;
inline long lastSeconds = 0;
inline void (*onSet)() = nullptr;  // runs inside settimeofday(): what a reader sees while the clock moves
// What time() returns while it is 0 or more; -1 leaves the real clock. settimeofday() moves it to the set time.
inline int64_t now = -1;
}  // namespace fake_clock
inline int fake_settimeofday(const timeval* tv, const void*) {
  ++fake_clock::sets;
  fake_clock::lastSeconds = static_cast<long>(tv->tv_sec);
  if (fake_clock::now >= 0) fake_clock::now = static_cast<int64_t>(tv->tv_sec);
  if (fake_clock::onSet) fake_clock::onSet();
  return 0;
}
#define settimeofday fake_settimeofday

// time() as a function-like macro. The std headers a test includes later (gtest) come first, so the macro never
// reaches their declarations.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
inline time_t fake_time(time_t* out) {
  if (fake_clock::now < 0) return std::time(out);
  const time_t value = static_cast<time_t>(fake_clock::now);
  if (out) *out = value;
  return value;
}
#define time(arg) fake_time(arg)

inline void sntp_set_sync_status(int status) { fake_sntp::status = status; }
// The weak function of the pinned framework, replaced by src/readingstats/time/SntpStep.cpp when linked.
void sntp_sync_time(struct timeval* tv);

inline bool esp_sntp_enabled() { return fake_sntp::enabled; }
// The pinned esp_sntp.h defines esp_sntp_restart as sntp_restart; the real one does nothing while SNTP is off.
inline bool sntp_restart() {
  if (!fake_sntp::enabled) return false;
  ++fake_sntp::restarts;
  fake_sntp::restartTick = fake_arduino::ticks;
  if (fake_sntp::onRestart) fake_sntp::onRestart();
  return true;
}
#define esp_sntp_restart sntp_restart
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
