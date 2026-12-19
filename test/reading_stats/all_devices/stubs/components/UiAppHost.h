#pragma once

// Declaration-only stand-in for src/components/UiAppHost.h. AllDevicesActivity.h names
// only UiScreen and freeink::ui::ActionEvent; the test never constructs the activity.
class GfxRenderer;

namespace freeink::ui {
struct ActionEvent;
}

class UiAppHost {
 public:
  struct ScreenStub;
  using UiScreen = ScreenStub;

 protected:
  explicit UiAppHost(const GfxRenderer&) {}
};
