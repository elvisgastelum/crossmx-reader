#if CROSSMX_READING_STATS

#include "StatsNetSession.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <WiFi.h>

#include <optional>
#include <string>

#include "WifiCredentialStore.h"
#include "activities/RenderLock.h"
#include "network/WifiPowerSaveGuard.h"
#include "sync/SyncRequest.h"

namespace {
constexpr unsigned long JOIN_TIMEOUT_MS = 10000;

bool tryJoin(const WifiCredential& network) {
  LOG_INF("RSN", "Joining %s", network.ssid.c_str());
  WiFi.disconnect(true, true);
  delay(100);
  WiFi.begin(network.ssid.c_str(), network.password.c_str());
  const unsigned long deadline = millis() + JOIN_TIMEOUT_MS;
  while (WiFi.status() != WL_CONNECTED && millis() < deadline) delay(100);
  if (WiFi.status() == WL_CONNECTED) return true;
  LOG_INF("RSN", "Join of %s timed out (status %d)", network.ssid.c_str(), static_cast<int>(WiFi.status()));
  return false;
}

// The join steps of main.cpp joinWifiForSleep (mode, scan and sort method, 10 s per network):
// keep them in step. It has no scan, battery check, popup or once-per-sleep latch, and the
// caller's WifiPowerSaveGuard does the job of its setSleep(false). It tries the last network
// used, then the first other saved one.
bool joinWifi() {
  WIFI_STORE.loadFromFile();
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
  if (!first) {
    LOG_INF("RSN", "Refresh: no saved Wi-Fi network");
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  if (!tryJoin(*first) && !(second && tryJoin(*second))) return false;
  trustedtime::startSync();  // snap the clock floor while the network is up
  return true;
}
}  // namespace

StatsPull::State StatsNetSession::refresh([[maybe_unused]] GfxRenderer& renderer, const dating::NoticeFn notice,
                                          void* const noticeContext) {
  const StatsPull::State gate = StatsPull::precheck();
  if (gate != StatsPull::State::OK) return gate;

  const bool ownsWifi = WiFi.status() != WL_CONNECTED;
  if (ownsWifi && !joinWifi()) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
    return StatsPull::State::FAILED;
  }

  // Before the power-save guard, the render lock and the loan: it waits and uses the SD card.
  (void)dating::dateBeforeUpload(notice, noticeContext);

  StatsPull::State state;
  {
    // Modem sleep can stall TLS for seconds; the previous mode comes back after the requests.
    WifiPowerSaveGuard psGuard;
#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
    RenderLock lock;
    GfxRenderer::FrameBufferLoan loan(renderer);
#endif
    SyncRequest sync;
    state = StatsPull::refresh(sync);
  }
  LOG_INF("RSN", "Refresh: state=%d", static_cast<int>(state));

  if (ownsWifi) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
  }
  return state;
}

#endif
