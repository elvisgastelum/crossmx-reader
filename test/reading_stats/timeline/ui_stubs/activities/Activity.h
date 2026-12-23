// Host stub: records what the screen asks of ActivityManager.
#pragma once
#include <GfxRenderer.h>

#include <functional>
#include <memory>
#include <string>

#include "MappedInputManager.h"

struct ActivityResult {};
using ActivityResultHandler = std::function<void(const ActivityResult&)>;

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
  void requestUpdateAndWait() { render(RenderLock{}); }
  void startActivityForResult(std::unique_ptr<Activity>&& activity, ActivityResultHandler) {
    child = std::move(activity);
  }
  static void finish() { ++finished; }

  static inline int finished = 0;
  int updates = 0;
  std::unique_ptr<Activity> child;

 protected:
  std::string name;
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
};
