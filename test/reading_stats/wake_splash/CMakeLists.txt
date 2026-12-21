# The "Syncing device" page at a power-button wake. SplashRuleTest: the pure rule over the real SleepPolicy.
# SplashRunTest: the real SplashRun over the real ClockSyncRun, WifiJoin, NetworkTime, TimeSource, TimeState, Dating and
# the held store, against the fake radio, credential store, clock, SNTP and SD card of the neighbouring stubs, plus a
# fake battery and USB state of its own. Nothing of the page, the activities or the settings is linked.
rs_add_test(SplashRuleTest
  SOURCES SplashRuleTest.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp)

rs_add_test(SplashRunTest
  SOURCES SplashRunTest.cpp
          ${REPO_ROOT}/src/readingstats/power/SplashRun.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockSyncRun.cpp
          ${REPO_ROOT}/src/readingstats/power/SilentSync.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp
          ${REPO_ROOT}/src/network/WifiJoin.cpp
          ${REPO_ROOT}/src/readingstats/dating/Dating.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualSet.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/dating
           ${REPO_ROOT}/src/readingstats/time)
target_compile_definitions(SplashRunTest PRIVATE FREEINK_DEVICE_X4=1)
