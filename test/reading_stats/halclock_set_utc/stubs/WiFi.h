// Host stub for WiFi: counts the status checks that only the NTP path makes.
#pragma once

constexpr int WL_CONNECTED = 3;

namespace fake_wifi {
inline int statusCalls = 0;
}  // namespace fake_wifi

struct WiFiClass {
  int status() const {
    ++fake_wifi::statusCalls;
    return WL_CONNECTED;
  }
};
inline WiFiClass WiFi;
