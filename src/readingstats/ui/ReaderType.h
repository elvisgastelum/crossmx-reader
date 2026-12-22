#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include "readingstats/StatsMath.h"

namespace readingstats {

// The reader type of the busiest time of day: the headline of Reading Rhythm and its row in the hub.
inline const char* readerType(const StatsMath::TimeOfDay bucket) {
  switch (bucket) {
    case StatsMath::MORNING:
      return tr(STR_RS_READER_MORNING);
    case StatsMath::AFTERNOON:
      return tr(STR_RS_READER_AFTERNOON);
    case StatsMath::EVENING:
      return tr(STR_RS_READER_EVENING);
    default:
      return tr(STR_RS_READER_NIGHT);
  }
}

}  // namespace readingstats
#endif
