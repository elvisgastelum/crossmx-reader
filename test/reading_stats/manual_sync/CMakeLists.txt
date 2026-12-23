# The sync the user starts, from manualSync::run and StatsNetSession::refresh to the requests. The real sources and
# link-level fakes of ../sleep_sync. BackCancelTest is apart: its stubs/ replace MappedInputManager.h and HalGPIO.h.
rs_add_test(ManualSyncTest
  SOURCES ManualSyncTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/ManualSync.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsNetSession.cpp
          ${REPO_ROOT}/src/readingstats/sync/SyncProcess.cpp
          ${REPO_ROOT}/src/readingstats/sync/AutomaticSync.cpp
          ${REPO_ROOT}/src/readingstats/sync/ClockStep.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsSteps.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsPull.cpp
          ${REPO_ROOT}/src/readingstats/sync/ProgressTitles.cpp
          ${REPO_ROOT}/src/readingstats/StatsMerge.cpp
          ${REPO_ROOT}/src/readingstats/StatsSource.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsParsers.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsUploader.cpp
          ${REPO_ROOT}/src/readingstats/sync/UploadState.cpp
          ${REPO_ROOT}/src/readingstats/sync/SeenRecords.cpp
          ${REPO_ROOT}/src/readingstats/sync/PendingPosition.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsSyncClient.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsDeviceId.cpp
          ${REPO_ROOT}/src/sync/SyncEngine.cpp
          ${REPO_ROOT}/src/sync/SyncOnSleep.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/lib/KOReaderSync/KOReaderSyncClient.cpp
          ${REPO_ROOT}/lib/KOReaderSync/ProgressComparison.cpp
          ${REPO_ROOT}/lib/FsHelpers/FsHelpers.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockSyncRun.cpp
          ${REPO_ROOT}/src/readingstats/power/SyncAge.cpp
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
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../wake_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wake_splash/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../sync_process/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../chip_repair/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../clock_step/stubs  # CrossPointSettings.h; harness/http comes first
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness
           ${REPO_ROOT}/lib/Serialization
           ${CMAKE_CURRENT_SOURCE_DIR}/../../fs_helpers/stubs
           ${REPO_ROOT}/lib/FsHelpers
           ${REPO_ROOT}/lib/Epub
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync
           ${REPO_ROOT}/src/readingstats/dating
           ${REPO_ROOT}/src/readingstats/time
  LIBS rs_i18n)
target_compile_definitions(ManualSyncTest PRIVATE FREEINK_DEVICE_X4=1
                           RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")

rs_add_test(BackCancelTest
  SOURCES BackCancelTest.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats/sync)
