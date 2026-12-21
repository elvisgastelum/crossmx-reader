// Host stub for the Wi-Fi join test: the saved networks in memory.
#pragma once
#include <optional>
#include <string>
#include <vector>

struct WifiCredential {
  std::string ssid;
  std::string password;
};

namespace fake_store {
inline std::vector<WifiCredential> saved;
inline std::string last;
inline int loads = 0;
}  // namespace fake_store

class WifiCredentialStore {
 public:
  static WifiCredentialStore& getInstance() {
    static WifiCredentialStore instance;
    return instance;
  }
  bool loadFromFile() {
    ++fake_store::loads;
    return true;
  }
  size_t getCredentialCount() const { return fake_store::saved.size(); }
  std::optional<WifiCredential> getCredentialAt(size_t index) const {
    if (index >= fake_store::saved.size()) return std::nullopt;
    return fake_store::saved[index];
  }
  std::optional<WifiCredential> findCredential(const std::string& ssid) const {
    for (const WifiCredential& credential : fake_store::saved) {
      if (credential.ssid == ssid) return credential;
    }
    return std::nullopt;
  }
  std::string getLastConnectedSsid() const { return fake_store::last; }
};

#define WIFI_STORE WifiCredentialStore::getInstance()
