// Host stub for reading-stats transport tests. Shadows harness/KOReaderCredentialStore.h so the
// key is the real MD5 hex of the password, as KOReaderCredentialStore::getMd5Password() returns it.
#pragma once
#include <string>
#include <vector>

enum class KOReaderServerType { CROSSPOINT, KOSYNC, OTHER };
enum class DocumentMatchMethod { FILENAME, BINARY };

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

  KOReaderServerType getServerType() const { return serverType; }
  DocumentMatchMethod getMatchMethod() const { return DocumentMatchMethod::FILENAME; }
  bool supportsRichProgress() const { return serverType == KOReaderServerType::CROSSPOINT; }
  bool supportsExtendedMetadata() const { return serverType == KOReaderServerType::CROSSPOINT; }
  bool getSyncClippings() const { return false; }
  bool hasCredentials() const { return credentials; }
  const std::vector<Header>& getCustomHeaders() const { return customHeaders; }
  std::string getUsername() const { return username; }
  std::string getMd5Password() const { return md5Password; }
  std::string getBasicAuthorization() const { return "Basic cmVhZGVyOnBhc3M="; }  // reader:pass
  std::string getBaseUrl() const { return baseUrl; }
};
inline SyncCredentials syncCredentials;
#define KOREADER_STORE syncCredentials
