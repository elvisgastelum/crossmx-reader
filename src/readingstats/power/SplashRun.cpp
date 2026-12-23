#if CROSSMX_READING_STATS

#include "SplashRun.h"

#include <HalClock.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>

#include "SplashRule.h"
#include "SyncAge.h"
#include "WifiCredentialStore.h"
#include "readingstats/sync/AutomaticSync.h"
#include "readingstats/sync/ClockStep.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/TimeSource.h"

namespace splashRun {

namespace {
constexpr uint8_t MARKER_VERSION = 1;

bool savedWifi() {
  if (WIFI_STORE.getCredentialCount() == 0) WIFI_STORE.loadFromFile();
  return WIFI_STORE.getCredentialCount() > 0;
}

bool writeMarker() {
  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(MARKER_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool wrote = file.write(&MARKER_VERSION, 1) == 1;
  const bool closed = file.close();
  if (wrote && closed) return true;
  Storage.remove(MARKER_PATH);
  return false;
}
}  // namespace

bool takeMarker() {
  if (!Storage.exists(MARKER_PATH)) return false;
  Storage.remove(MARKER_PATH);
  return true;
}

bool start(const bool userWake) {
  if (!userWake || !automaticSync::allowsWifi(syncProcess::Trigger::WAKE_SPLASH)) return false;

  // The cheap inputs first: the saved networks and the battery are read only when the rest says yes.
  splashRule::Inputs in;
  in.userWake = true;
  in.automaticSync = true;
  in.account = KOREADER_STORE.hasCredentials();
  in.clockChip = halClock.isAvailable();
  in.chipTimeSet = in.clockChip && clockStep::chipTimeSet();
  in.keepsClock = clockPolicy::keepsClock();
  in.networkTime = timeSource::snapshot().synced;
  in.secondsSinceSync = syncAge::seconds();
  in.savedWifi = true;
  if (!splashRule::due(in)) return false;

  in.savedWifi = savedWifi();
  in.battery.known = powerManager.readBatteryLevel(in.battery.percent);
  in.usbPower = gpio.isUsbConnected();
  if (!splashRule::due(in)) return false;

  if (!writeMarker()) {
    LOG_ERR("CLK", "Splash marker not written, no splash");
    return false;
  }
  syncAge::restart();  // also for a run that crashes
  return true;
}

void ended() {
  if (Storage.exists(MARKER_PATH)) Storage.remove(MARKER_PATH);
}

}  // namespace splashRun

#endif
