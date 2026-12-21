// Host stub: the radio mode is settable, so a test can switch the radio on and off.
#pragma once
constexpr int WL_CONNECTED = 3;
constexpr int WIFI_MODE_NULL = 0;
constexpr int WIFI_MODE_STA = 1;
namespace fake {
inline int wifiMode = WIFI_MODE_NULL;
}
struct WiFiClass {
  int getMode() const { return fake::wifiMode; }
};
inline WiFiClass WiFi;
