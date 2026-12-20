#if CROSSMX_READING_STATS

#include "SessionEvent.h"

#include <cstdio>

#include "util/PluginEvents.h"

namespace sessionEvent {

void emitDated(const heldSessions::Held& held, const int64_t datedStart) {
  if (!held.hasPluginDoc || held.path[0] == '\0') return;
  if (!pluginevents::anySubscriber(pluginevents::Event::ReaderSession)) return;

  char document[2 * heldSessions::DOC_BYTES + 1];
  for (size_t i = 0; i < heldSessions::DOC_BYTES; ++i) snprintf(document + 2 * i, 3, "%02x", held.pluginDoc[i]);
  char startTime[24];
  char endTime[24];
  char duration[16];
  char startProgress[8];
  char endProgress[8];
  snprintf(startTime, sizeof(startTime), "%lld", static_cast<long long>(datedStart));
  snprintf(endTime, sizeof(endTime), "%lld", static_cast<long long>(datedStart + held.seconds));
  snprintf(duration, sizeof(duration), "%lu", static_cast<unsigned long>(held.seconds));
  snprintf(startProgress, sizeof(startProgress), "%u", held.startBp);
  snprintf(endProgress, sizeof(endProgress), "%u", held.endBp);
  const pluginevents::Var vars[] = {{"book", held.path},
                                    {"document", document},
                                    {"start_time", startTime},
                                    {"end_time", endTime},
                                    {"duration_seconds", duration},
                                    {"start_progress_bp", startProgress},
                                    {"end_progress_bp", endProgress},
                                    {"progress_scale", "10000"}};
  pluginevents::emit(pluginevents::Event::ReaderSession, vars, 8);
}

}  // namespace sessionEvent

#endif
