# The clock flow with "Keep clock during sleep" off, against Baseline.inc: the output of the same scenarios on
# commit 69c6f563 (record_baseline.sh). The sleep, wake and clock code is real; the device, the storage and the
# network time are the fakes of the neighbouring stub folders, on one clock (stubs/). The syncs
# (silentWakeSync::run, clockSyncRun::run) are fakes in the test: they have their own tests.
# stubs/ comes first and merges the Arduino and Preferences stubs of wake_route/ and trustedtime_sync/; the rest
# of those two folders and the others follow. harness/ comes before lib/hal so that its HalMemory wins.
set(SDK ${REPO_ROOT}/freeink-sdk/libs/hardware)
rs_add_test(PolicyOffTest
  SOURCES PolicyOffTest.cpp
          Scenarios.cpp
          FirmwareNow.cpp
          Hardware.cpp
          ${REPO_ROOT}/lib/hal/HalGPIO.cpp
          ${REPO_ROOT}/lib/hal/HalPowerManager.cpp
          ${SDK}/BatteryMonitor/src/BatteryMonitor.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
          ${REPO_ROOT}/src/activities/reader/ReaderSession.cpp
          ${REPO_ROOT}/src/readingstats/ClockDisplay.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/LocalStats.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/dating/Dating.cpp
          ${REPO_ROOT}/src/readingstats/dating/UploadDating.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockLog.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockSleep.cpp
          ${REPO_ROOT}/src/readingstats/power/DriftLog.cpp
          ${REPO_ROOT}/src/readingstats/power/SilentSync.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp
          ${REPO_ROOT}/src/readingstats/power/SplashRun.cpp
          ${REPO_ROOT}/src/readingstats/power/SyncAge.cpp
          ${REPO_ROOT}/src/readingstats/session/SessionStamp.cpp
          ${REPO_ROOT}/src/readingstats/time/ClockPolicy.cpp
          ${REPO_ROOT}/src/readingstats/time/DeviceTime.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualSet.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/ui/ClockSetModel.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
           ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wake_route/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../clock_policy/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../clock_display/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../drift_log/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../battery_level/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness
           ${REPO_ROOT}/lib/hal
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/dating
           ${REPO_ROOT}/src/readingstats/time
           ${REPO_ROOT}/src/activities/reader
           ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include
           ${SDK}/BatteryMonitor/include
           ${SDK}/BoardConfig/include
           ${SDK}/PowerManager/include
  LIBS rs_i18n)
target_compile_definitions(PolicyOffTest PRIVATE FREEINK_DEVICE_X4=1 FREEINK_DEVICE_X3=1 ESP_IDF_VERSION_MAJOR=5
                                                CROSSPOINT_VERSION="2.1.0")
