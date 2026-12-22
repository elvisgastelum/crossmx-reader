# The book sync, called by the "Syncing device" page and as the book step of the shared process. Real: WakeSync,
# SyncProcess, SyncEngine, SyncOnSleep, SyncRequest, RemotePosition, ProgressComparison, SeenRecords, PendingPosition,
# KOReaderSyncClient, ReadingSessionLog, StatsUploader
# (with what it needs), SplashRun, ClockSyncRun, WifiJoin, Dating, the held store and the time files. Faked at link
# level in the test: clippingSync, bookmarkSync, KOReaderDocumentId, ProgressMapper (toSavedProgress, toCrossPoint and
# fromRichPosition) and StatsPull::refresh. stubs/ comes first: the heap, the book, the renderer and its loan, the
# render lock and the SD card reads and writes of this test. The other stubs come from the neighbouring folders.
rs_add_test(WakeSyncTest
  SOURCES WakeSyncTest.cpp
          ${REPO_ROOT}/src/sync/WakeSync.cpp
          ${REPO_ROOT}/src/sync/SyncEngine.cpp
          ${REPO_ROOT}/src/sync/SyncOnSleep.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/src/sync/RemotePosition.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/lib/KOReaderSync/KOReaderSyncClient.cpp
          ${REPO_ROOT}/lib/KOReaderSync/ProgressComparison.cpp
          ${REPO_ROOT}/lib/FsHelpers/FsHelpers.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsUploader.cpp
          ${REPO_ROOT}/src/readingstats/sync/UploadState.cpp
          ${REPO_ROOT}/src/readingstats/sync/SeenRecords.cpp
          ${REPO_ROOT}/src/readingstats/sync/PendingPosition.cpp
          ${REPO_ROOT}/src/readingstats/sync/SyncProcess.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsSyncClient.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsDeviceId.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/power/SplashRun.cpp
          ${REPO_ROOT}/src/readingstats/power/SyncAge.cpp
          ${REPO_ROOT}/src/readingstats/sync/AutomaticSync.cpp
          ${REPO_ROOT}/src/readingstats/sync/ClockStep.cpp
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
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wake_splash/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../sync_process/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../chip_repair/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../clock_step/stubs  # CrossPointSettings.h; harness/http comes first
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness  # its PersistableStore.h must shadow the one in lib/Serialization
           ${REPO_ROOT}/lib/Serialization
           ${CMAKE_CURRENT_SOURCE_DIR}/../../fs_helpers/stubs
           ${REPO_ROOT}/lib/FsHelpers
           ${REPO_ROOT}/lib/Epub
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/dating
           ${REPO_ROOT}/src/readingstats/time)
target_compile_definitions(WakeSyncTest PRIVATE FREEINK_DEVICE_X4=1)
