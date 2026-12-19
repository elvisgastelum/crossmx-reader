#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

#include "readingstats/StatsMath.h"

// Pure figures of the Reading Rhythm screen, kept apart from the renderer so
// host tests can check them.
namespace readingstats {
namespace RhythmModel {

constexpr uint8_t kBuckets = StatsMath::TIME_OF_DAY_COUNT;

// Whole percent of each bucket in tod, in StatsMath order. Rounded by largest
// remainder, so the shares add up to exactly 100. False, leaving every share
// 0, when tod holds no time.
inline bool shares(const uint32_t (&tod)[kBuckets], uint8_t (&out)[kBuckets]) {
  uint64_t total = 0;
  for (uint8_t i = 0; i < kBuckets; ++i) {
    out[i] = 0;
    total += tod[i];
  }
  if (total == 0) return false;

  uint64_t remainder[kBuckets];
  uint8_t given = 0;
  for (uint8_t i = 0; i < kBuckets; ++i) {
    const uint64_t scaled = static_cast<uint64_t>(tod[i]) * 100;
    out[i] = static_cast<uint8_t>(scaled / total);
    remainder[i] = scaled % total;
    given += out[i];
  }
  // Each leftover point goes to the largest remainder; ties go to the earlier bucket.
  while (given < 100) {
    uint8_t best = 0;
    for (uint8_t i = 1; i < kBuckets; ++i) {
      if (remainder[i] > remainder[best]) best = i;
    }
    ++out[best];
    remainder[best] = 0;
    ++given;
  }
  return true;
}

// The bucket of the reader-type headline: the one with the most time. Ties go
// to the earlier bucket in StatsMath order (morning first).
inline StatsMath::TimeOfDay headline(const uint32_t (&tod)[kBuckets]) {
  uint8_t best = 0;
  for (uint8_t i = 1; i < kBuckets; ++i) {
    if (tod[i] > tod[best]) best = i;
  }
  return static_cast<StatsMath::TimeOfDay>(best);
}

// Hour range of a bucket, read from StatsMath::timeOfDay so the screen always
// matches how sessions are counted: from <= hour < to.
inline void hours(const StatsMath::TimeOfDay bucket, uint8_t& from, uint8_t& to) {
  uint8_t h = 0;
  while (h < 24 && StatsMath::timeOfDay(h) != bucket) ++h;
  from = h;
  while (h < 24 && StatsMath::timeOfDay(h) == bucket) ++h;
  to = h;
}

// Index of today in ScreenDays::calendar (index 83 is this week's Sunday), or
// -1 when today is NO_DAY.
inline int8_t calendarToday(const int32_t today) {
  if (today == StatsMath::NO_DAY) return -1;
  return static_cast<int8_t>(StatsMath::CALENDAR_DAYS - 7 + StatsMath::weekday(today));
}

}  // namespace RhythmModel
}  // namespace readingstats
#endif
