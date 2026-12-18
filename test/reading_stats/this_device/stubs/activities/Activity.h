#pragma once

// Declaration-only stand-in for src/activities/Activity.h, so the test can include
// ThisDeviceActivity.h without the device UI headers. Nothing here is instantiated.
class GfxRenderer;
class MappedInputManager;
class RenderLock;

class Activity {
 public:
  Activity(const char*, GfxRenderer& renderer, MappedInputManager& mappedInput)
      : renderer(renderer), mappedInput(mappedInput) {}
  virtual ~Activity() = default;
  virtual void onEnter() {}
  virtual void loop() {}
  virtual void render(RenderLock&&) {}

 protected:
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
};
