// Host stub: a fixed slow-clock calibration.
#pragma once
#include <cstdint>
inline uint32_t esp_clk_slowclk_cal_get() { return 3600000; }
