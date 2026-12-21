#include "SyncRequest.h"

#include <BuildScratch.h>
#include <HalMemory.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>
#include <Memory.h>
#include <SyncDeadline.h>
#include <strings.h>

#include <cstring>

SyncRequest::SyncRequest() {
#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
  buffer = reinterpret_cast<char*>(buildscratch::claim(BUFFER_SIZE));
#else
  buffer = makeUniqueNoThrow<char[]>(BUFFER_SIZE).release();
#endif
  http = makeUniqueNoThrow<freeink::SecureHttpClient>();
  if (http) http->setInsecure();
}

SyncRequest::~SyncRequest() {
#if defined(CONFIG_IDF_TARGET_ESP32C3) && CONFIG_IDF_TARGET_ESP32C3
  if (buffer) buildscratch::release(reinterpret_cast<uint8_t*>(buffer));
#else
  delete[] buffer;
#endif
}

bool SyncRequest::ready() const {
  const auto heap = HalMemory::getDefaultHeap();
  return buffer && http && heap.freeBytes >= 40000 && heap.largestBlockBytes >= 20000;
}

std::string SyncRequest::account() { return KOREADER_STORE.getUsername() + "@" + KOREADER_STORE.getBaseUrl(); }

bool SyncRequest::supportsDeltaSync(const std::string& url) {
  JsonDocument doc;
  return send(url, doc) && doc["sync_version"].as<unsigned>() == 2;
}

size_t SyncRequest::serialize(const JsonDocument& doc, char* out, const size_t size) {
  if (doc.overflowed() || measureJson(doc) >= size) return 0;
  return serializeJson(doc, out, size);
}

bool SyncRequest::parse(JsonDocument& doc, char* text, const size_t length) {
  return !deserializeJson(doc, text, length, DeserializationOption::NestingLimit(4));
}

bool SyncRequest::send(const std::string& url, JsonDocument& doc, const bool upload) {
  size_t payloadSize = 0;
  if (upload) {
    payloadSize = serialize(doc, buffer, BUFFER_SIZE);
    if (payloadSize == 0) {
      LOG_ERR("SYNC", "Request exceeds buffer");
      return false;
    }
  }
  return transfer(url, upload ? "PUT" : "GET", payloadSize, doc);
}

bool SyncRequest::sendBody(const std::string& url, const size_t length, JsonDocument& response) {
  return length < BUFFER_SIZE && transfer(url, "PUT", length, response);
}

bool SyncRequest::transfer(const std::string& url, const char* method, const size_t payloadSize, JsonDocument& doc) {
  doc.clear();
  if (!http->begin(url)) {
    LOG_ERR("SYNC", "Invalid sync URL");
    return false;
  }
  // addHeader() appends, so a configured Authorization header replaces Basic auth instead of duplicating it.
  bool customAuthorization = false;
  for (const auto& header : KOREADER_STORE.getCustomHeaders()) {
    if (header.name.empty()) continue;
    http->addHeader(header.name, header.value);
    if (strcasecmp(header.name.c_str(), "Authorization") == 0) customAuthorization = true;
  }
  http->addHeader("x-auth-user", KOREADER_STORE.getUsername());
  http->addHeader("x-auth-key", KOREADER_STORE.getMd5Password());
  if (!customAuthorization) http->addHeader("Authorization", KOREADER_STORE.getBasicAuthorization());
  http->addHeader("Content-Type", "application/json");
  size_t received = 0;
  const int status = SyncDeadline::send(*http, method, reinterpret_cast<const uint8_t*>(buffer), payloadSize,
                                        [&](const uint8_t* data, const size_t length) {
                                          if (length >= BUFFER_SIZE - received) return false;
                                          memcpy(buffer + received, data, length);
                                          received += length;
                                          return true;
                                        });
  if (status != 200 || !http->responseComplete()) {
    LOG_ERR("SYNC", "HTTP %d (complete=%d)", status, http->responseComplete());
    return false;
  }
  buffer[received] = '\0';
  if (!parse(doc, buffer, received)) {
    LOG_ERR("SYNC", "Invalid response");
    return false;
  }
  return true;
}

#if CROSSMX_READING_STATS  // crossmx: reading-stats
int SyncRequest::exchange(const Method method, const std::string& url, const size_t length, JsonDocument& doc,
                          const JsonDocument& filter, const uint8_t nestingLimit, const size_t maxBody) {
  doc.clear();
  const bool put = method == Method::PUT;
  if ((put && length >= BUFFER_SIZE) || !http->begin(url)) {
    LOG_ERR("SYNC", "Invalid stats request");
    return 0;
  }
  // The same headers as transfer(); test/reading_stats/sync pins them.
  bool customAuthorization = false;
  for (const auto& header : KOREADER_STORE.getCustomHeaders()) {
    if (header.name.empty()) continue;
    http->addHeader(header.name, header.value);
    if (strcasecmp(header.name.c_str(), "Authorization") == 0) customAuthorization = true;
  }
  http->addHeader("x-auth-user", KOREADER_STORE.getUsername());
  http->addHeader("x-auth-key", KOREADER_STORE.getMd5Password());
  if (!customAuthorization) http->addHeader("Authorization", KOREADER_STORE.getBasicAuthorization());
  http->addHeader("Content-Type", "application/json");
  const size_t cap = maxBody < BUFFER_SIZE ? maxBody : BUFFER_SIZE - 1;
  size_t received = 0;
  bool tooLong = false;
  // An over-long 200 stops the transfer. Other bodies are drained unread, so an error page
  // still reports its status.
  const int status = SyncDeadline::send(*http, put ? "PUT" : "GET", reinterpret_cast<const uint8_t*>(buffer),
                                        put ? length : 0, [&](const uint8_t* data, const size_t size) {
                                          if (tooLong || size > cap - received) {
                                            tooLong = true;
                                            return http->getStatus() != 200;
                                          }
                                          memcpy(buffer + received, data, size);
                                          received += size;
                                          return true;
                                        });
  if (status <= 0 || !http->responseComplete()) {
    LOG_ERR("SYNC", "Stats HTTP %d (complete=%d)", status, http->responseComplete());
    return 0;
  }
  if (status != 200) {
    LOG_ERR("SYNC", "Stats HTTP %d", status);
    return status;
  }
  if (tooLong) {
    LOG_ERR("SYNC", "Stats response exceeds %u bytes", static_cast<unsigned>(cap));
    return 0;
  }
  if (deserializeJson(doc, buffer, received, DeserializationOption::Filter(filter),
                      DeserializationOption::NestingLimit(nestingLimit))) {
    doc.clear();
    LOG_ERR("SYNC", "Invalid stats response");
    return 0;
  }
  return status;
}
#endif
