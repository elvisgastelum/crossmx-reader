# TimelineStore: the session log plus the cached days of the other readers. The same stubs as the merge test;
# stubs/ comes first: its HalMemory.h counts the blocks the store allocates.
set(TIMELINE_STORE_SOURCES
  ${REPO_ROOT}/src/readingstats/TimelineStore.cpp
  ${REPO_ROOT}/src/readingstats/StatsSource.cpp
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
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp)

rs_add_test(ReadingStatsTimelineTest
  SOURCES TimelineStoreTest.cpp
          ${TIMELINE_STORE_SOURCES}
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync
  LIBS rs_i18n)
target_compile_definitions(ReadingStatsTimelineTest PRIVATE RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")

# The Timeline screen's texts, pages and drawing, with the recording renderer of ../sleep/stubs.
rs_add_test(ReadingStatsTimelineScreenTest
  SOURCES TimelineScreenTest.cpp
          ${TIMELINE_STORE_SOURCES}
          ${REPO_ROOT}/src/readingstats/ui/TimelineModel.cpp
          ${REPO_ROOT}/src/readingstats/ui/TimelineView.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/ui/WrapText.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../sleep/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync
           ${REPO_ROOT}/lib/EpdFont
  LIBS rs_i18n)

# The real TimelineActivity over ui_stubs/; the test stands in for Book Stats.
rs_add_test(ReadingStatsTimelineActivityTest
  SOURCES TimelineActivityTest.cpp
          ${TIMELINE_STORE_SOURCES}
          ${REPO_ROOT}/src/readingstats/ui/TimelineActivity.cpp
          ${REPO_ROOT}/src/readingstats/ui/TimelineModel.cpp
          ${REPO_ROOT}/src/readingstats/ui/TimelineView.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/ui/WrapText.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/util/ButtonNavigator.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/ui_stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../sleep/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync
           ${REPO_ROOT}/lib/EpdFont
  LIBS rs_i18n)
