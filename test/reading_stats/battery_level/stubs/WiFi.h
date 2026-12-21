// Host stub: WiFi is off, so setPowerSaving() is not blocked.
#pragma once
constexpr int WL_CONNECTED = 3;
constexpr int WIFI_MODE_NULL = 0;
struct WiFiClass {
  int getMode() const { return WIFI_MODE_NULL; }
};
inline WiFiClass WiFi;
