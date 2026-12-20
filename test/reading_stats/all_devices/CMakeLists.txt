# fillAllDevices() is a template in AllDevicesActivity.h. stubs/ comes first so its
# Activity.h stands in for the device one. FinishedBooksRows.cpp supplies formatDay and
# yearOfDay. StatsSource.cpp and the sources it needs link for the merge test (same list and
# stubs as ../merge's source test). rs_i18n (date/) supplies the real generated strings.
rs_add_test(ReadingStatsAllDevicesTest
  SOURCES AllDevicesTest.cpp
          ${REPO_ROOT}/src/readingstats/StatsSource.cpp
          ${REPO_ROOT}/src/readingstats/StatsMerge.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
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
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync
           ${REPO_ROOT}/src/readingstats/ui
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)

# UploadState's upload result record. Same stubs as ../upload: the cache HalStorage and a
# deterministic esp_random.h.
rs_add_test(ReadingStatsUploadResultTest
  SOURCES UploadResultTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/UploadState.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${REPO_ROOT}/src/readingstats/sync)
