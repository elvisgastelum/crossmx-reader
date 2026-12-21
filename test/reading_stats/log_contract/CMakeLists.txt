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

# The reader flush while a manual time check is pending: the session is held on every board and appended after the
# check. Stub order is the one of session_stamp/, with the chip stub first: HalClock with isAvailable() and setUtc().
rs_add_test(ManualCheckLogContractTest
  SOURCES ManualCheckLogContractTest.cpp
          ${REPO_ROOT}/src/readingstats/session/SessionStamp.cpp
          ${REPO_ROOT}/src/readingstats/dating/UploadDating.cpp
          ${REPO_ROOT}/src/readingstats/dating/Dating.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualSet.cpp
          ${REPO_ROOT}/src/readingstats/time/ChipRepair.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../chip_repair/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/dating
           ${REPO_ROOT}/src/readingstats/time)
