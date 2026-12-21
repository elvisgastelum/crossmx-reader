# When a silent clock sync is due and what a crash in one leaves: the real SilentSync.cpp alone, no hardware. The
# RTC record is a plain global here, and esp_attr.h comes from trustedtime_sync/stubs.
rs_add_test(SilentSyncTest
  SOURCES SilentSyncTest.cpp
          ${REPO_ROOT}/src/readingstats/power/SilentSync.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs)

# One clock correction over the real WifiJoin, NetworkTime, TimeSource and StepLog (with the held store it keeps),
# against the fake radio and credential store of wifi_join/stubs, the fake clock and SNTP of trustedtime_sync/stubs
# and the in-memory SD card of held/stubs. The source list is part of the test: no dating, upload, sync engine,
# settings, activity or plugin source is linked, so a clock sync cannot reach any of them.
rs_add_test(ClockSyncRunTest
  SOURCES ClockSyncRunTest.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockSyncRun.cpp
          ${REPO_ROOT}/src/network/WifiJoin.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/time)
