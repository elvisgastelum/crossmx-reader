#if CROSSMX_READING_STATS

#include <TrustedTime.h>
#include <esp_sntp.h>
#include <sys/time.h>

#include <ctime>

#include "TimeSource.h"

// Replaces the weak sntp_sync_time() of the pinned esp-idf (v5.5.5, components/lwip/apps/sntp/sntp.c:40-63),
// which lwIP calls from its own task for every SNTP answer. In the default immediate mode it sets the
// clock, marks the sync COMPLETED and calls the registered sync callback. This does the same, with the
// floor write called directly because the callback is bypassed (trustedtime::init() still registers it),
// and also records the step: the system time before and after it. A flag-off build links the weak default.
// The boot floor restore in trustedtime::init() calls settimeofday() itself and is not a step.
void sntp_sync_time(struct timeval* tv) {
  const int64_t before = static_cast<int64_t>(time(nullptr));
  timeSource::beginStep();  // readers see the clock may move before the record does
  settimeofday(tv, nullptr);
  sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED);
  timeSource::recordStep(before, static_cast<int64_t>(tv->tv_sec));
  // After the record, so the NVS write of the floor (it can erase a page) is not part of the window readers wait out.
  trustedtime::note();
}

#endif
