// Host stub for the Back cancel test: only the raw contact state.
#pragma once

struct FakeGpio {
  bool raw = false;
  bool rawInputActive() { return raw; }
};
inline FakeGpio gpio;
