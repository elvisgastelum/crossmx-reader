# Stats Refresh and the server stats cache. Same stubs as the upload test: ../upload/stubs
# (HalClock with isAvailable(), deterministic esp_random), ../cache/stubs (HalStorage with
# replaceFile), harness/http (scripted SecureHttpClient and credential store) and trustedtime_sync/stubs for
# the time state StatsUploader reads.
rs_add_test(ReadingStatsPullTest
  SOURCES PullTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsPull.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsParsers.cpp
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
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync)
target_compile_definitions(ReadingStatsPullTest PRIVATE RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")
