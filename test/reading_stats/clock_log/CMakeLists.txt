# Which lines a sleep, a wake and a sync add to the clock log, over the real log, correction file and TimeSource.
# Same stub order as step_log/, after stubs/ (the device and its battery) and the settable WiFi of drift_log/.
rs_add_test(ClockLogTest
  SOURCES ClockLogTest.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockLog.cpp
          ${REPO_ROOT}/src/readingstats/power/DriftLog.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../drift_log/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/time)
target_compile_definitions(ClockLogTest PRIVATE CROSSPOINT_VERSION="2.1.0")
