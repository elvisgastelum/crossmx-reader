// Host stub for the Wi-Fi join test: a fake radio on the fake millis() clock of
// trustedtime_sync/stubs. It records what the helper asks of it.
#pragma once
#include <Arduino.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

enum wl_status_t { WL_IDLE_STATUS = 0, WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
enum wifi_mode_t { WIFI_OFF = 0, WIFI_MODE_NULL = 0, WIFI_STA = 1 };
enum wifi_scan_method_t { WIFI_FAST_SCAN = 0, WIFI_ALL_CHANNEL_SCAN = 1 };
enum wifi_sort_method_t { WIFI_CONNECT_AP_BY_SIGNAL = 0, WIFI_CONNECT_AP_BY_SECURITY = 1 };
constexpr int16_t WIFI_SCAN_RUNNING = -1;
constexpr int16_t WIFI_SCAN_FAILED = -2;

namespace fake_wifi {
constexpr unsigned long NEVER = ~0UL;

struct AccessPoint {
  std::string ssid;
  int32_t rssi;
};

inline std::vector<AccessPoint> inRange;                // what a scan lists, in this order
inline std::map<std::string, unsigned long> joinAfter;  // ms from begin() to connected; absent = never
inline unsigned long scanMs = 1000;                     // ms from the scan start to its result; NEVER = never
inline bool scanRefused = false;                        // scanNetworks() fails at once
inline bool scanFails = false;                          // the scan ends with WIFI_SCAN_FAILED

// What the helper did, in order: "mode", "persistent:0", "scanMethod", "sortMethod", "disconnect:1:1",
// "begin:<ssid>:<password>", "scan:async", "scan:sync", "scanDelete".
inline std::vector<std::string> calls;
inline void (*onCall)(const std::string& call) = nullptr;  // runs after each recorded call
inline wifi_mode_t currentMode = WIFI_OFF;
inline std::vector<unsigned long> beginTicks;
inline int touches = 0;  // every call that changes the radio
inline int scanStarts = 0;
inline int scanDeletes = 0;
inline int sleepCalls = 0;      // setSleep() calls
inline bool modemSleep = true;  // the last setSleep() argument; true until one is made
inline bool scanning = false;
inline unsigned long scanBegan = 0;
inline bool joining = false;
inline std::string joiningSsid;
inline unsigned long joinBegan = 0;

inline void note(const std::string& call) {
  calls.push_back(call);
  if (onCall) onCall(call);
}

inline void reset() {
  currentMode = WIFI_OFF;
  onCall = nullptr;
  inRange.clear();
  joinAfter.clear();
  scanMs = 1000;
  scanRefused = false;
  scanFails = false;
  calls.clear();
  beginTicks.clear();
  touches = 0;
  scanStarts = 0;
  scanDeletes = 0;
  sleepCalls = 0;
  modemSleep = true;
  scanning = false;
  joining = false;
  joiningSsid.clear();
}

inline std::vector<std::string> begins() {
  std::vector<std::string> ssids;
  for (const std::string& call : calls) {
    if (call.rfind("begin:", 0) != 0) continue;
    const size_t end = call.find(':', 6);
    ssids.push_back(call.substr(6, end - 6));
  }
  return ssids;
}
}  // namespace fake_wifi

struct FakeString {
  std::string value;
  const char* c_str() const { return value.c_str(); }
};

struct FakeWiFi {
  void mode(wifi_mode_t newMode) {
    ++fake_wifi::touches;
    fake_wifi::currentMode = newMode;
    fake_wifi::note("mode");
  }
  bool setSleep(bool on) {
    ++fake_wifi::sleepCalls;
    fake_wifi::modemSleep = on;
    return true;
  }
  wifi_mode_t getMode() const { return fake_wifi::currentMode; }
  void persistent(bool on) {
    ++fake_wifi::touches;
    fake_wifi::note(on ? "persistent:1" : "persistent:0");
  }
  void setScanMethod(wifi_scan_method_t method) {
    ++fake_wifi::touches;
    fake_wifi::note(method == WIFI_ALL_CHANNEL_SCAN ? "scanMethod:all" : "scanMethod:fast");
  }
  void setSortMethod(wifi_sort_method_t method) {
    ++fake_wifi::touches;
    fake_wifi::note(method == WIFI_CONNECT_AP_BY_SIGNAL ? "sortMethod:signal" : "sortMethod:other");
  }
  void disconnect(bool wifiOff, bool eraseAp = false) {
    ++fake_wifi::touches;
    fake_wifi::joining = false;
    if (wifiOff) fake_wifi::currentMode = WIFI_OFF;
    fake_wifi::note(std::string("disconnect:") + (wifiOff ? "1" : "0") + ":" + (eraseAp ? "1" : "0"));
  }
  void begin(const char* ssid, const char* password) {
    ++fake_wifi::touches;
    fake_wifi::currentMode = WIFI_STA;
    fake_wifi::joining = true;
    fake_wifi::joiningSsid = ssid;
    fake_wifi::joinBegan = millis();
    fake_wifi::beginTicks.push_back(millis());
    fake_wifi::note(std::string("begin:") + ssid + ":" + password);
  }
  wl_status_t status() const {
    if (!fake_wifi::joining) return WL_DISCONNECTED;
    const auto it = fake_wifi::joinAfter.find(fake_wifi::joiningSsid);
    if (it == fake_wifi::joinAfter.end()) return WL_DISCONNECTED;
    return millis() - fake_wifi::joinBegan >= it->second ? WL_CONNECTED : WL_IDLE_STATUS;
  }
  int16_t scanNetworks(bool async) {
    ++fake_wifi::touches;
    ++fake_wifi::scanStarts;
    fake_wifi::note(async ? "scan:async" : "scan:sync");
    if (fake_wifi::scanRefused) return WIFI_SCAN_FAILED;
    fake_wifi::scanning = true;
    fake_wifi::scanBegan = millis();
    return WIFI_SCAN_RUNNING;
  }
  int16_t scanComplete() const {
    if (!fake_wifi::scanning) return WIFI_SCAN_FAILED;
    if (fake_wifi::scanMs == fake_wifi::NEVER || millis() - fake_wifi::scanBegan < fake_wifi::scanMs) {
      return WIFI_SCAN_RUNNING;
    }
    if (fake_wifi::scanFails) return WIFI_SCAN_FAILED;
    return static_cast<int16_t>(fake_wifi::inRange.size());
  }
  void scanDelete() {
    ++fake_wifi::touches;
    ++fake_wifi::scanDeletes;
    fake_wifi::scanning = false;
    fake_wifi::note("scanDelete");
  }
  FakeString SSID(int16_t i) const { return {fake_wifi::inRange.at(i).ssid}; }
  int32_t RSSI(int16_t i) const { return fake_wifi::inRange.at(i).rssi; }
};

inline FakeWiFi WiFi;
