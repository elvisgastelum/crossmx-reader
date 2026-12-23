// Host stub: a renderer that is not started until begin(), as on a silent wake. The loan follows
// lib/GfxRenderer/GfxRenderer.cpp: without a framebuffer it is inert, with one it lends the bytes to buildscratch.
#pragma once
#include <BuildScratch.h>

#include <cstdint>

namespace fake_gfx {
inline int begins = 0;
inline int loansMade = 0;  // loan objects constructed
inline int loansOpened = 0;
inline int loansClosed = 0;
inline uint8_t frameBuffer[48000];
inline bool lent() { return loansOpened > loansClosed; }
}  // namespace fake_gfx

class GfxRenderer {
 public:
  void begin() {
    ++fake_gfx::begins;
    started = true;
  }
  bool hasFrameBuffer() const { return started && !fake_gfx::lent(); }

  class FrameBufferLoan {
   public:
    explicit FrameBufferLoan(GfxRenderer& renderer) {
      ++fake_gfx::loansMade;
      if (!renderer.hasFrameBuffer()) return;
      ++fake_gfx::loansOpened;
      active_ = true;
      buildscratch::lend(fake_gfx::frameBuffer, sizeof(fake_gfx::frameBuffer));
    }
    ~FrameBufferLoan() { end(); }
    void end() {
      if (!active_) return;
      active_ = false;
      buildscratch::reclaim();
      ++fake_gfx::loansClosed;
    }
    FrameBufferLoan(const FrameBufferLoan&) = delete;
    FrameBufferLoan& operator=(const FrameBufferLoan&) = delete;

   private:
    bool active_ = false;
  };

 private:
  bool started = false;
};
