// Host stub: records every pin call.
#pragma once
#include <cstdint>

#include "FakeHardware.h"

using gpio_num_t = int;
using esp_err_t = int;
constexpr gpio_num_t GPIO_NUM_13 = 13;
constexpr int GPIO_MODE_OUTPUT = 1;
constexpr int GPIO_INTR_DISABLE = 0;
constexpr int GPIO_INTR_LOW_LEVEL = 4;

struct gpio_config_t {
  uint64_t pin_bit_mask;
  int mode;
  int pull_up_en;
  int pull_down_en;
  int intr_type;
};

inline esp_err_t gpio_config(const gpio_config_t* config) {
  for (int pin = 0; pin < 64; ++pin) {
    if (config->pin_bit_mask >> pin & 1) fake_hw::op(config->mode == GPIO_MODE_OUTPUT ? "output" : "config", pin);
  }
  return 0;
}
inline esp_err_t gpio_hold_en(gpio_num_t pin) { return fake_hw::op("hold", pin), 0; }
inline esp_err_t gpio_hold_dis(gpio_num_t pin) { return fake_hw::op("release", pin), 0; }
inline esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level) {
  return fake_hw::op(level ? "high" : "low", pin), 0;
}
inline esp_err_t gpio_set_direction(gpio_num_t pin, int) { return fake_hw::op("output", pin), 0; }
inline esp_err_t gpio_set_intr_type(gpio_num_t, int) { return 0; }
inline esp_err_t gpio_wakeup_enable(gpio_num_t, int) { return 0; }
inline esp_err_t gpio_wakeup_disable(gpio_num_t) { return 0; }
inline void gpio_deep_sleep_hold_en() {}
