#include "WifiJoin.h"

#include <Arduino.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "WifiCredentialStore.h"
#if CROSSMX_READING_STATS  // crossmx: reading-stats
#include "readingstats/time/NetworkTime.h"
#else
#include <TrustedTime.h>
#endif

namespace wifiJoin {

namespace {

constexpr size_t MAX_NETWORKS = 2;

bool stopRequested(const Options& options) { return options.stop && options.stop(options.stopContext); }

bool limitReached(const Options& options, const unsigned long began) {
  return options.limitMs != 0 && millis() - began >= options.limitMs;
}

// True when the call must end now; `result` says why.
bool interrupted(const Options& options, const unsigned long began, Result& result) {
  if (stopRequested(options)) {
    result = Result::STOPPED;
    return true;
  }
  if (limitReached(options, began)) {
    result = Result::TIME_LIMIT;
    return true;
  }
  return false;
}

// The last network used, then the first other saved one. No scan.
std::vector<WifiCredential> pickLastThenOther() {
  const std::string last = WIFI_STORE.getLastConnectedSsid();
  std::optional<WifiCredential> first = last.empty() ? std::nullopt : WIFI_STORE.findCredential(last);
  std::optional<WifiCredential> second;
  for (size_t i = 0; i < WIFI_STORE.getCredentialCount() && !second; i++) {
    std::optional<WifiCredential> saved = WIFI_STORE.getCredentialAt(i);
    if (!saved || (first && saved->ssid == first->ssid)) continue;
    if (first) {
      second = std::move(saved);
    } else {
      first = std::move(saved);
    }
  }
  std::vector<WifiCredential> picked;
  if (first) picked.push_back(std::move(*first));
  if (second) picked.push_back(std::move(*second));
  return picked;
}

// The saved networks a scan finds, best first: the last one used, then the strongest. The scan costs a
// few seconds but avoids waiting out the join timeout on a network that is not there.
// Returns false when stopped or out of time; `result` then says why.
bool pickByScan(const Options& options, const unsigned long began, std::vector<WifiCredential>& picked,
                Result& result) {
  const std::string last = WIFI_STORE.getLastConnectedSsid();
  std::vector<std::pair<int32_t, WifiCredential>> inRange;

  // Async, so a stop or the limit is seen every POLL_MS instead of after the whole scan.
  int16_t found = WiFi.scanNetworks(true);
  while (found != WIFI_SCAN_FAILED) {
    found = WiFi.scanComplete();
    if (found != WIFI_SCAN_RUNNING) break;
    if (interrupted(options, began, result)) {
      WiFi.scanDelete();  // also makes the core ignore a scan result that comes in later
      return false;
    }
    delay(POLL_MS);
  }
  for (int16_t i = 0; i < found; i++) {
    auto cred = WIFI_STORE.findCredential(WiFi.SSID(i).c_str());
    if (!cred) continue;
    // A network can be listed once per access point; keep its strongest entry.
    const int32_t rssi = cred->ssid == last ? INT32_MAX : WiFi.RSSI(i);
    const auto same = std::find_if(inRange.begin(), inRange.end(),
                                   [&](const auto& entry) { return entry.second.ssid == cred->ssid; });
    if (same == inRange.end()) {
      inRange.emplace_back(rssi, std::move(*cred));
    } else if (rssi > same->first) {
      same->first = rssi;
    }
  }
  WiFi.scanDelete();
  for (size_t i = 0; i < inRange.size() && i < MAX_NETWORKS; i++) {
    const auto best = std::max_element(inRange.begin(), inRange.end(),
                                       [](const auto& a, const auto& b) { return a.first < b.first; });
    picked.push_back(std::move(best->second));
    best->first = INT32_MIN;  // taken
  }
  return true;
}

// One attempt: JOINED, FAILED after NETWORK_TIMEOUT_MS, STOPPED or TIME_LIMIT.
Result tryNetwork(const Options& options, const unsigned long began, const WifiCredential& network) {
  LOG_INF(options.logTag, "Joining %s", network.ssid.c_str());
  WiFi.disconnect(true, true);
  delay(POLL_MS);
  Result ended = Result::STOPPED;
  if (interrupted(options, began, ended)) return ended;
  WiFi.begin(network.ssid.c_str(), network.password.c_str());
  const unsigned long networkBegan = millis();
  while (true) {
    if (stopRequested(options)) return Result::STOPPED;
    if (WiFi.status() == WL_CONNECTED) return Result::JOINED;
    if (limitReached(options, began)) return Result::TIME_LIMIT;
    if (millis() - networkBegan >= NETWORK_TIMEOUT_MS) break;
    delay(POLL_MS);
  }
  LOG_INF(options.logTag, "Join of %s timed out (status %d)", network.ssid.c_str(), static_cast<int>(WiFi.status()));
  return Result::FAILED;
}

}  // namespace

Result join(const Options& options) {
  const unsigned long began = millis();
  WIFI_STORE.loadFromFile();
  if (WIFI_STORE.getCredentialCount() == 0) return Result::NO_NETWORK;  // the radio stays untouched

  WiFi.mode(WIFI_STA);
  std::vector<WifiCredential> networks;
  Result result = Result::NO_NETWORK;
  const bool scan = options.pick == Pick::SCAN_ALWAYS ||
                    (options.pick == Pick::SCAN_IF_SEVERAL && WIFI_STORE.getCredentialCount() > 1);
  if (scan) {
    if (!pickByScan(options, began, networks, result)) return result;
  } else if (options.pick == Pick::LAST_THEN_OTHER) {
    networks = pickLastThenOther();
  } else if (auto only = WIFI_STORE.getCredentialAt(0)) {
    networks.push_back(std::move(*only));
  }
  if (networks.empty()) return Result::NO_NETWORK;

  // Same preparation as the WiFi screen's connect: no SDK-stored network, a clean station state after
  // the scan, and the strongest access point of a network that has several.
  WiFi.persistent(false);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  // A network can be in range and still refuse the join (changed password, weak signal), so a second
  // saved network gets one attempt.
  for (const WifiCredential& network : networks) {
    if (interrupted(options, began, result)) return result;
    result = tryNetwork(options, began, network);
    if (result == Result::JOINED) {
      requestNetworkTime();
      return Result::JOINED;
    }
    if (result != Result::FAILED) return result;
  }
  return Result::FAILED;
}

void requestNetworkTime() {
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  networkTime::request();
#else
  trustedtime::startSync();
#endif
}

bool sleepBatteryAllows(const bool known, const uint16_t percent) { return !known || percent >= SLEEP_MIN_BATTERY; }

}  // namespace wifiJoin
