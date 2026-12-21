// Host stub: the renderer only lends its framebuffer, and says when it is lent.
#pragma once

namespace fake_gfx {
inline int loansOpened = 0;
inline int loansClosed = 0;
inline bool lent() { return loansOpened > loansClosed; }
}  // namespace fake_gfx

class GfxRenderer {
 public:
  class FrameBufferLoan {
   public:
    explicit FrameBufferLoan(GfxRenderer&) {
      ++fake_gfx::loansOpened;
      active_ = true;
    }
    ~FrameBufferLoan() { end(); }
    void end() {
      if (!active_) return;
      active_ = false;
      ++fake_gfx::loansClosed;
    }
    FrameBufferLoan(const FrameBufferLoan&) = delete;
    FrameBufferLoan& operator=(const FrameBufferLoan&) = delete;

   private:
    bool active_ = false;
  };
};
