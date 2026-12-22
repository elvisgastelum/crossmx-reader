#if CROSSMX_READING_STATS

#include "AutomaticSync.h"

#include <HalStorage.h>
#include <KOReaderCredentialStore.h>

bool automaticSync::allowsWifi(const syncProcess::Trigger trigger) {
  if (syncProcess::settingAllowsWifi(trigger, /*automaticSync=*/false)) return true;
  const bool saved = Storage.exists(KOReaderCredentialStore::getFilePath());
  const bool loaded = KOREADER_STORE.loadFromFile();
  return (loaded || !saved) && syncProcess::settingAllowsWifi(trigger, KOREADER_STORE.getSyncOnSleep());
}

#endif
