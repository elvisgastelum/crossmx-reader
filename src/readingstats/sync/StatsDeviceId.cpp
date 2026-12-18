#if CROSSMX_READING_STATS

#include "StatsDeviceId.h"

#include <esp_mac.h>

#include <cstdint>
#include <cstdio>

std::string statsDeviceId::get() {
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  char id[LENGTH + 1];
  snprintf(id, sizeof(id), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return id;
}

#endif
