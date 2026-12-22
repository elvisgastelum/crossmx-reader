// Automatic Sync on a new install: the real KOReaderCredentialStore is created once per process, so each board gets its
// own process.
#include <ArduinoJson.h>
#include <gtest/gtest.h>
#include <sys/wait.h>
#include <unistd.h>

#include "HalGPIO.h"
#include "HalStorage.h"
#include "KOReaderCredentialStore.h"

namespace {

// Runs `check` in a child process whose store does not exist yet. True when it returned true.
template <typename Check>
bool onNewInstall(const bool confirmedX4, const Check check) {
  const pid_t child = fork();
  if (child == 0) {
    gpio.confirmedX4 = confirmedX4;
    _exit(!KOREADER_STORE.loadFromFile() && check() ? 0 : 1);
  }
  int status = -1;
  return child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

TEST(NewInstallTest, AnX4StartsWithAutomaticSyncOnAndAnyOtherBoardWithItOff) {
  EXPECT_TRUE(onNewInstall(true, [] { return KOREADER_STORE.getSyncOnSleep(); }));
  EXPECT_TRUE(onNewInstall(false, [] { return !KOREADER_STORE.getSyncOnSleep(); }));
}

TEST(NewInstallTest, TurningItOffInTheFirstSaveOfAnX4IsKept) {
  EXPECT_TRUE(onNewInstall(true, [] {
    auto& store = KOREADER_STORE;
    store.setCredentials("reader", "secret");
    store.setSyncOnSleep(false);
    if (!store.saveToFile()) return false;
    store.setSyncOnSleep(true);
    return store.loadFromFile() && !store.getSyncOnSleep();
  }));
}

TEST(NewInstallTest, TurningItOnOnAnotherBoardIsKeptWithoutAMarker) {
  EXPECT_TRUE(onNewInstall(false, [] {
    auto& store = KOREADER_STORE;
    store.setSyncOnSleep(true);
    if (!store.saveToFile()) return false;
    store.setSyncOnSleep(false);
    return store.loadFromFile() && store.getSyncOnSleep() &&
           fake::files["/.crosspoint/koreader.json"].find("autoSyncSet") == std::string::npos;
  }));
}

}  // namespace
