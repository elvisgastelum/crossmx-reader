// Host stub for reading-stats transport tests. Shadows harness/KOReaderCredentialStore.h so the
// key is the real MD5 hex of the password, as KOReaderCredentialStore::getMd5Password() returns it.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum class KOReaderServerType { CROSSPOINT, KOSYNC, OTHER };
enum class DocumentMatchMethod { FILENAME, BINARY };
enum class KOReaderSyncBehavior : uint8_t { ASK_EVERY_TIME = 0, SMART = 1 };

struct SyncCredentials {
  struct Header {
    std::string name, value;
  };
  KOReaderServerType serverType = KOReaderServerType::CROSSPOINT;
  bool credentials = true;
  std::vector<Header> customHeaders;
  std::string username = "reader";
  std::string password = "pass";
  std::string md5Password = "1a1dc91c907325c69271ddf0c944bc72";  // md5("pass")
  std::string baseUrl = "https://sync.test";
  // Settings a test may change; the defaults are what the stub always answered.
  DocumentMatchMethod matchMethod = DocumentMatchMethod::FILENAME;
  bool syncClippings = false;
  bool syncOnSleep = true;
  bool sendMetadata = false;
  KOReaderSyncBehavior syncBehavior = KOReaderSyncBehavior::SMART;

  bool readable = true;  // false: the saved file cannot be read
  static const char* getFilePath() { return "/.crosspoint/koreader.json"; }
  bool loadFromFile() { return readable; }

  KOReaderServerType getServerType() const { return serverType; }
  DocumentMatchMethod getMatchMethod() const { return matchMethod; }
  bool supportsRichProgress() const { return serverType == KOReaderServerType::CROSSPOINT; }
  bool supportsExtendedMetadata() const { return serverType == KOReaderServerType::CROSSPOINT; }
  bool getSyncClippings() const { return syncClippings; }
  bool getSyncOnSleep() const { return syncOnSleep; }
  bool getSendMetadata() const { return sendMetadata; }
  KOReaderSyncBehavior getSyncBehavior() const { return syncBehavior; }
  bool hasCredentials() const { return credentials; }
  const std::vector<Header>& getCustomHeaders() const { return customHeaders; }
  std::string getUsername() const { return username; }
  std::string getMd5Password() const { return md5Password; }
  std::string getBasicAuthorization() const { return "Basic cmVhZGVyOnBhc3M="; }  // reader:pass
  std::string getBaseUrl() const { return baseUrl; }
};
inline SyncCredentials syncCredentials;
using KOReaderCredentialStore = SyncCredentials;
#define KOREADER_STORE syncCredentials
