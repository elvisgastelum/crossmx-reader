// Host stub: scripted reset and wake causes; records the timer.
#pragma once
#include <cstdint>

#include "FakeHardware.h"

enum {
  ESP_RST_UNKNOWN,
  ESP_RST_POWERON,
  ESP_RST_SW,
  ESP_RST_DEEPSLEEP,
  ESP_RST_EXT,
  ESP_RST_PANIC,
  ESP_RST_INT_WDT,
  ESP_RST_TASK_WDT,
  ESP_RST_WDT,
  ESP_RST_BROWNOUT,
  ESP_RST_SDIO,
  ESP_RST_USB,
  ESP_RST_PWR_GLITCH,
  ESP_RST_CPU_LOCKUP
};
enum { ESP_SLEEP_WAKEUP_UNDEFINED, ESP_SLEEP_WAKEUP_EXT1, ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_GPIO };
#define ESP_SLEEP_WAKEUP_ALL 99
inline int esp_reset_reason() { return fake_hw::resetReason; }
inline int esp_sleep_get_wakeup_cause() { return fake_hw::wakeupCause; }
inline void esp_sleep_disable_wakeup_source(int) {}
inline void esp_sleep_enable_timer_wakeup(uint64_t us) { fake_hw::op("timer", static_cast<int>(us / 1000000)); }
inline void esp_sleep_enable_gpio_wakeup() {}
inline void esp_light_sleep_start() {}
