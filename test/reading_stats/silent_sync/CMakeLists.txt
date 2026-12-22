# When a silent clock sync is due and what a crash in one leaves: the real SilentSync.cpp alone, no hardware. The
# RTC record is a plain global here, and esp_attr.h comes from trustedtime_sync/stubs.
rs_add_test(SilentSyncTest
  SOURCES SilentSyncTest.cpp
          ${REPO_ROOT}/src/readingstats/power/SilentSync.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs)

# One clock correction over the real WifiJoin, NetworkTime, TimeSource and StepLog (with the held store it keeps),
# against the fake radio and credential store of wifi_join/stubs, the fake clock and SNTP of trustedtime_sync/stubs
# and the in-memory SD card of held/stubs. It is the correction of the "Syncing device" page. The source list is part of
# the test: no dating, upload, sync engine, settings, activity or plugin source is linked, so it cannot reach them.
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

# The sync of a timer wake, from silentWakeSync::run to the requests, built as for the X4 (an ESP32-C3), so the
# statistics steps lock the renderer and the requests take their buffer from buildscratch. Faked at link level in the
# test: clippingSync, bookmarkSync, KOReaderDocumentId, ProgressMapper, the time zone and the plugin events. stubs/
# comes first: a renderer that is not started, the settings and the last open book. The other stubs come from the
# neighbouring folders.
rs_add_test(SilentWakeSyncTest
  SOURCES SilentWakeSyncTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/SilentWakeSync.cpp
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
          ${REPO_ROOT}/src/sync/WakeSync.cpp
          ${REPO_ROOT}/src/sync/SyncEngine.cpp
          ${REPO_ROOT}/src/sync/SyncOnSleep.cpp
          ${REPO_ROOT}/src/sync/RemotePosition.cpp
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
          ${REPO_ROOT}/src/readingstats/session/SessionEvent.cpp
          ${REPO_ROOT}/src/readingstats/time/DeviceTime.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualSet.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/lib/Memory/BuildScratch.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wake_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wake_splash/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../sync_process/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../chip_repair/stubs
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
target_compile_definitions(SilentWakeSyncTest PRIVATE FREEINK_DEVICE_X4=1 CONFIG_IDF_TARGET_ESP32C3=1
                           RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")
