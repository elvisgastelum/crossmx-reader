// Host stub: the power-save mode WifiPowerSaveGuard reads and sets. Each change is reported to the test.
#pragma once

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
enum wifi_ps_type_t { WIFI_PS_NONE, WIFI_PS_MIN_MODEM };

namespace fake_ps {
inline wifi_ps_type_t mode = WIFI_PS_MIN_MODEM;
inline void (*onSet)(wifi_ps_type_t mode) = nullptr;
}  // namespace fake_ps

inline esp_err_t esp_wifi_get_ps(wifi_ps_type_t* mode) {
  *mode = fake_ps::mode;
  return ESP_OK;
}
inline esp_err_t esp_wifi_set_ps(const wifi_ps_type_t mode) {
  fake_ps::mode = mode;
  if (fake_ps::onSet) fake_ps::onSet(mode);
  return ESP_OK;
}
