#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>

class GfxRenderer;

namespace clockSync {

// Sync clock now when the chip must not (or cannot) be written: waits for a new SNTP answer, dates the held sessions
// (which runs the manual check), delivers their plugin events, and writes the shown time into timeBuf. False when no
// new answer arrived in time. Main task only.
bool runWithoutChip(GfxRenderer& renderer, char* timeBuf, size_t timeBufSize);

}  // namespace clockSync

#endif
