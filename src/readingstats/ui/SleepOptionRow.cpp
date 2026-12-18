#if CROSSMX_READING_STATS
#include "SleepOptionRow.h"

#include <I18n.h>

namespace readingstats {

// Stub: RST-27 wires the Off / Full / Cover + band choice here.
const char* SleepOptionRow::label() const { return tr(STR_RS_SLEEP_ROW); }
const char* SleepOptionRow::value() const { return nullptr; }
bool SleepOptionRow::canActivate() const { return false; }
void SleepOptionRow::activate() {}
bool SleepOptionRow::handleInput(MappedInputManager&) { return false; }
bool SleepOptionRow::render(GfxRenderer&, MappedInputManager&) { return false; }

}  // namespace readingstats
#endif
