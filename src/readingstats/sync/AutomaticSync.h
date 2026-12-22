#pragma once

#if CROSSMX_READING_STATS

#include "SyncProcess.h"

// The saved Automatic Sync setting, for the whole run of a trigger: syncProcess::settingAllowsWifi() with the store
// loaded.
namespace automaticSync {

// Whether this trigger may turn Wi-Fi on: true for the user's own sync, false when the file cannot be read, and the
// default of the board while there is no file (a new install). It loads KOREADER_STORE, except for the user's own
// sync. Main task only, with the SD card mounted.
//
// syncProcess::run() does not ask. When the answer is no, the caller must not start the run.
bool allowsWifi(syncProcess::Trigger trigger);

}  // namespace automaticSync

#endif
