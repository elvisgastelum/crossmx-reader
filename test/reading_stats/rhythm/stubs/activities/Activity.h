#pragma once

#include <memory>
#include <utility>
#include <vector>

// Small stand-in for src/activities: a stack of activities where finish() returns to
// the caller, as ActivityManager does. The pop waits for step(), so an activity is
// never deleted inside its own loop().
class GfxRenderer;
class MappedInputManager;

class RenderLock {
 public:
  RenderLock() {}
  ~RenderLock() {}  // not trivial, so an unused lock gives no warning
};

class Activity {
 public:
  Activity(const char*, GfxRenderer& renderer, MappedInputManager& mappedInput)
      : renderer(renderer), mappedInput(mappedInput) {}
  virtual ~Activity() = default;
  virtual void onEnter() {}
  virtual void loop() {}
  virtual void render(RenderLock&&) {}

  static void finish();
  void requestUpdate();

 protected:
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
};

struct ActivityStack {
  std::vector<std::unique_ptr<Activity>> stack;
  bool updateRequested = false;
  bool finishing = false;

  void open(std::unique_ptr<Activity> activity) {
    stack.push_back(std::move(activity));
    stack.back()->onEnter();
    renderIfRequested();
  }

  // One main loop pass: input, then the pop finish() asked for, then a requested render.
  void step() {
    stack.back()->loop();
    if (finishing) {
      finishing = false;
      stack.pop_back();
      updateRequested = !stack.empty();
    }
    renderIfRequested();
  }

  void renderIfRequested() {
    if (!updateRequested) return;
    updateRequested = false;
    stack.back()->render(RenderLock());
  }
};

inline ActivityStack activities;

inline void Activity::finish() { activities.finishing = true; }
inline void Activity::requestUpdate() { activities.updateRequested = true; }
