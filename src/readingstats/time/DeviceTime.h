#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// The clock reading a session upload sends as device_time for a batch stamped from the system clock.
namespace deviceTime {

// Every non-chip session line is network time already: it was stamped from raw time() after an SNTP step, or
// dated from the step before it was logged. So the batch carries raw time() while it is trusted network time:
// SNTP has set the clock this power-on and, when the clock keeps running in sleep, the last sync is less than
// 6 hours old (not the trusted floor, which can sit ahead of it and would move the dated batch again, and not a
// manual offset). Otherwise there is no clock the server could compare the dated sessions with, so `out` is
// 0 and the upload leaves device_time out. Always true: the trusted clock is never the answer.
bool forSystemClockBatch(int64_t& out);

}  // namespace deviceTime

#endif
