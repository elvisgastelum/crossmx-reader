// Host header for reading-stats UI header tests. The reading-stats PersistableStore
// stub in harness/ has no PersistableStore template, and the settings and recent-books
// stores derive from it, so the UI headers use the real header. Its .cpp is not built.
#pragma once

#include "../../../../lib/Serialization/PersistableStore.h"
