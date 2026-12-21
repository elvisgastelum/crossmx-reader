#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include "readingstats/time/TimeState.h"

namespace readingstats {

// Dates and day figures exist on every board once the time is known: trusted, drifting or estimated.
// Only a never-synced reader has none; totals still count every session.
constexpr bool datesKnown(const timeState::State state) { return state != timeState::State::NeverSynced; }

// The one-line note for screens with day figures: "Estimated until Wi-Fi sync" while the date is drifting or
// estimated, the never-synced note while there is none, nullptr when the date is trusted.
inline const char* dateNote(const timeState::State state) {
  switch (state) {
    case timeState::State::Drifting:
    case timeState::State::Estimated:
      return tr(STR_RS_ESTIMATED_NOTE);
    case timeState::State::NeverSynced:
      return tr(STR_RS_NEVER_SYNCED_NOTE);
    case timeState::State::Trusted:
      break;
  }
  return nullptr;
}

}  // namespace readingstats
#endif
