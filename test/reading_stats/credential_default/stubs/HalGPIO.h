#pragma once

// The board question the credential store asks. False stands for an X3, an X4 Pro and an unclear detection.
struct HalGPIO {
  bool confirmedX4 = false;
  bool isConfirmedX4() const { return confirmedX4; }
};

inline HalGPIO gpio;
