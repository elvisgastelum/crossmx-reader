#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// The clock reading a session upload sends as device_time for a batch stamped from the system clock.
namespace deviceTime {

// True with raw time() once SNTP has set the clock this power-on: the sessions of that batch were dated from it,
// so it is sent as it is. Not the trusted floor, which can sit ahead of it and would move the dated batch again,
// and not a manual offset. False before a step: the caller keeps its own clock.
bool rawInTrustedSpan(int64_t& out);

}  // namespace deviceTime

#endif
