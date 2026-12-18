// Host stub for reading-stats UI header tests: the ESP-IDF GPIO names that the real
// BoardConfig.h uses. Functions are declared, not defined.
#pragma once

#include <cstdint>

using gpio_num_t = int;
using esp_err_t = int;

esp_err_t gpio_hold_en(gpio_num_t gpio);
esp_err_t gpio_hold_dis(gpio_num_t gpio);
esp_err_t gpio_set_level(gpio_num_t gpio, uint32_t level);
void gpio_deep_sleep_hold_en();
