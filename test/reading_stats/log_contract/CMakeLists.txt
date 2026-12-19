rs_add_test(ReadingStatsLogContractTest SOURCES SessionLogContractTest.cpp LIBS rs_session_log)

# The upload body with the flag on: device_time follows the SNTP state of this power-on. Compiles the log itself, since
# rs_session_log is built without the flag.
rs_add_test(ReadingStatsUploadDeviceTimeTest
  SOURCES UploadDeviceTimeTest.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/time/DeviceTime.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats/time)
