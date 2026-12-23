// Host stub: the saved Automatic Sync setting. The value before a load is the default of the board, as in the real
// store.
#pragma once
#include <HalStorage.h>

class KOReaderCredentialStore {
 public:
  bool syncOnSleep = true;
  bool savedSyncOnSleep = true;  // what the file holds
  bool readable = true;
  int loads = 0;

  static const char* getFilePath() { return "/.crosspoint/koreader.json"; }
  bool loadFromFile() {
    ++loads;
    if (!readable || !Storage.exists(getFilePath())) return false;
    syncOnSleep = savedSyncOnSleep;
    return true;
  }
  bool getSyncOnSleep() const { return syncOnSleep; }
};
inline KOReaderCredentialStore credentialStore;
#define KOREADER_STORE credentialStore
