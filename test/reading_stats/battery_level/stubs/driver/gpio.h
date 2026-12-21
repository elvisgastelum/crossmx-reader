// Host stub: the ESP-IDF GPIO names used by BoardConfig.h and HalPowerManager.cpp.
#pragma once
#include <cstdint>

using gpio_num_t = int;
using esp_err_t = int;
constexpr gpio_num_t GPIO_NUM_13 = 13;
constexpr int GPIO_MODE_OUTPUT = 1;
constexpr int GPIO_INTR_DISABLE = 0;
constexpr int GPIO_INTR_LOW_LEVEL = 4;

struct gpio_config_t {
  uint64_t pin_bit_mask;
  int mode;
  int intr_type;
};
inline esp_err_t gpio_config(const gpio_config_t*) { return 0; }
inline esp_err_t gpio_hold_en(gpio_num_t) { return 0; }
inline esp_err_t gpio_hold_dis(gpio_num_t) { return 0; }
inline esp_err_t gpio_set_level(gpio_num_t, uint32_t) { return 0; }
inline esp_err_t gpio_set_direction(gpio_num_t, int) { return 0; }
inline esp_err_t gpio_set_intr_type(gpio_num_t, int) { return 0; }
inline esp_err_t gpio_wakeup_enable(gpio_num_t, int) { return 0; }
inline esp_err_t gpio_wakeup_disable(gpio_num_t) { return 0; }
inline void gpio_deep_sleep_hold_en() {}
