#if CROSSMX_READING_STATS

#include "StatsNetSession.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <WiFi.h>

#include "activities/RenderLock.h"
#include "network/WifiJoin.h"
#include "network/WifiPowerSaveGuard.h"
#include "sync/SyncRequest.h"

StatsPull::State StatsNetSession::refresh([[maybe_unused]] GfxRenderer& renderer, const dating::NoticeFn notice,
                                          void* const noticeContext) {
  const StatsPull::State gate = StatsPull::precheck();
  if (gate != StatsPull::State::OK) return gate;

  const bool ownsWifi = WiFi.status() != WL_CONNECTED;
  if (ownsWifi) {
    // The last network used, then the first other saved one; no scan, battery check or popup. The
    // WifiPowerSaveGuard below does the job of the sleep join's setSleep(false).
    const wifiJoin::Result joined = wifiJoin::join({.pick = wifiJoin::Pick::LAST_THEN_OTHER, .logTag = "RSN"});
    if (joined == wifiJoin::Result::NO_NETWORK) LOG_INF("RSN", "Refresh: no saved Wi-Fi network");
    if (joined != wifiJoin::Result::JOINED) {
      WiFi.disconnect(false);
      WiFi.mode(WIFI_OFF);
      return StatsPull::State::FAILED;
    }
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
