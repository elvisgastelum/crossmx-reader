# The real sleep and wake code, from the policy down to the pin calls. The source list is part of the test: it
# links no settings, activity, session or plugin code. The sync of a timer wake (silentWakeSync::run) and the Automatic
# Sync setting are fakes here: they have their own tests. stubs/ comes before the stubs of the battery level test;
# the saved networks are the fake store of wifi_join/, whose WiFi.h must not win over the battery level one.
set(SDK ${REPO_ROOT}/freeink-sdk/libs/hardware)
rs_add_test(WakeRouteTest
  SOURCES WakeRouteTest.cpp
          ${REPO_ROOT}/lib/hal/HalGPIO.cpp
          ${REPO_ROOT}/lib/hal/HalPowerManager.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockSleep.cpp
          ${REPO_ROOT}/src/readingstats/power/SilentSync.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp
          ${REPO_ROOT}/src/readingstats/time/ClockPolicy.cpp
          ${SDK}/BatteryMonitor/src/BatteryMonitor.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../clock_policy/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../battery_level/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${REPO_ROOT}/lib/hal
           ${SDK}/BatteryMonitor/include
           ${SDK}/BoardConfig/include
           ${SDK}/PowerManager/include)
target_compile_definitions(WakeRouteTest PRIVATE FREEINK_DEVICE_X4=1 FREEINK_DEVICE_X3=1 ESP_IDF_VERSION_MAJOR=5)
