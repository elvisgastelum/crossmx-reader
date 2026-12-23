// Host stub: a tiny activity stack. finish() pops the top activity after its
// loop() returns, as ActivityManager does.
#pragma once
#include <GfxRenderer.h>

#include <memory>
#include <string>
#include <vector>

#include "MappedInputManager.h"

class RenderLock {
 public:
  RenderLock() { ++held; }
  RenderLock(const RenderLock&) = delete;
  ~RenderLock() { --held; }
  static inline int held = 0;
};

class Activity {
 public:
  Activity(std::string name, GfxRenderer& renderer, MappedInputManager& mappedInput)
      : name(std::move(name)), renderer(renderer), mappedInput(mappedInput) {}
  virtual ~Activity() = default;
  virtual void onEnter() {}
  virtual void loop() {}
  virtual void render(RenderLock&&) {}
  void requestUpdate(bool = false) { ++updates; }
  static void finish() { ++pendingPops; }

  static void open(std::unique_ptr<Activity> activity) {
    stack.push_back(std::move(activity));
    stack.back()->onEnter();
  }
  static void step() {
    stack.back()->loop();
    for (; pendingPops > 0 && !stack.empty(); --pendingPops, ++pops) stack.pop_back();
  }

  static inline std::vector<std::unique_ptr<Activity>> stack;
  static inline int pendingPops = 0;
  static inline int pops = 0;
  int updates = 0;

 protected:
  std::string name;
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
};
