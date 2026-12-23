# Stats snapshot upload. stubs/ first: HalClock.h with isAvailable() and a deterministic
# esp_random.h. Then the cache stubs (HalStorage with replaceFile) and harness/http
# (scripted SecureHttpClient and the credential store) shadow the shared stubs. Today comes from the
# real TimeSource and TimeState, which need the trustedtime_sync stubs (Arduino, Preferences, esp_*).
rs_add_test(ReadingStatsUploadTest
  SOURCES UploadTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsUploader.cpp
          ${REPO_ROOT}/src/readingstats/sync/UploadState.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsSyncClient.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsDeviceId.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync)
target_compile_definitions(ReadingStatsUploadTest PRIVATE RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")

# UploadState's upload result record.
rs_add_test(ReadingStatsUploadResultTest
  SOURCES UploadResultTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/UploadState.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${REPO_ROOT}/src/readingstats/sync)
