#pragma once
#if CROSSMX_READING_STATS

#include "activities/UiListActivity.h"
#include "readingstats/ui/ClockSetModel.h"

// Set Time / Set Date list on the Clock screen. Up/Down pick a row; Confirm or a tap steps a field up, Left/Right
// or a long press step it up or down. The Confirm row stores the time through manualClock::set and leaves the result
// in *out for the Clock screen, which owns it and outlives this screen.
class ClockSetActivity final : public UiListActivity {
 public:
  enum class Mode : uint8_t { TIME, DATE };

  ClockSetActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, Mode mode, clockSet::Applied* out);

  void onEnter() override;

 private:
  static constexpr int MAX_ROWS = 4;  // Day, Month, Year, Confirm

  int listCount() const override { return rowCount(); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  const char* headerTitle() const override;

  int rowCount() const { return mode_ == Mode::TIME ? 3 : 4; }
  bool fieldAt(int index, clockSet::Field& field) const;  // false for the Confirm row
  void stepRow(int index, int delta);
  void confirm();

  const Mode mode_;
  clockSet::Applied* const out_;
  clockSet::Fields fields_{};
  char values_[MAX_ROWS][16] = {};  // formatted in buildScreen; fits "12 PM" and a month number
  freeink::ui::ListItem rowItems_[MAX_ROWS]{};
};

#endif
