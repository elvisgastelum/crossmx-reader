// Host stub: the render lock records whether it is held.
#pragma once

namespace fake_lock {
inline int held = 0;   // locks alive now
inline int taken = 0;  // locks taken since the start
}  // namespace fake_lock

class Activity;

class RenderLock {
  bool isLocked = false;

 public:
  enum class Mode { Blocking, Try };
  explicit RenderLock(Mode = Mode::Blocking) {
    isLocked = true;
    ++fake_lock::held;
    ++fake_lock::taken;
  }
  RenderLock(const RenderLock&) = delete;
  RenderLock& operator=(const RenderLock&) = delete;
  ~RenderLock() { unlock(); }
  bool ownsLock() const { return isLocked; }
  void unlock() {
    if (!isLocked) return;
    isLocked = false;
    --fake_lock::held;
  }
  static bool peek() { return fake_lock::held > 0; }
};
