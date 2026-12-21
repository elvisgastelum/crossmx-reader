// Host stub: the sleep calls HalPowerManager.cpp names. Only the Picco path calls them.
#pragma once
#include <cstdint>

#define ESP_SLEEP_WAKEUP_ALL 0
inline void esp_sleep_disable_wakeup_source(int) {}
inline void esp_sleep_enable_timer_wakeup(uint64_t) {}
inline void esp_sleep_enable_gpio_wakeup() {}
inline void esp_light_sleep_start() {}
