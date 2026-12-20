#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "readingstats/held/HeldSessions.h"

// The plugin event of a session that was held and has just been dated (dating::setPublished).
//
// A session read while the clock had no date emits no reader.session at the reader flush: its start is not a
// date yet. When dating publishes it to the session log, this queues the same event the flush would have
// queued, with the dated start and end, so the plugin sees the times the session log and the server see.
// Sessions that were never held still emit at the flush, unchanged.
//
// The event goes into the plugin outbox like any other, in emission order: a held session dated after
// newer events (a later reader.exit, a sleep.enter) is queued behind them, and `ts` is the time it was
// queued. Delivery is the caller's drain; this only queues. Nothing is queued without a subscriber, without
// the binary document hash the flush stored (it is computed only when a plugin subscribed or binary KOReader
// matching was on), or for a session whose path was too long to hold.
namespace sessionEvent {

void emitDated(const heldSessions::Held& held, int64_t datedStart);

}  // namespace sessionEvent

#endif
