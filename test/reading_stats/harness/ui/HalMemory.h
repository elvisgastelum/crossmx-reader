// Host header for reading-stats UI header tests. The reading-stats HalMemory stub in
// harness/ has no PsramBuffer, which HomeCoverCache.h uses, so the UI headers use the
// real header. Its .cpp is not built.
#pragma once

#include "../../../../lib/hal/HalMemory.h"
