# The real sleep and wake code, from the policy down to the pin calls. The source list is part of the test: it
# links no settings, activity, session or plugin code, so a timer wake cannot reach any.
# stubs/ comes before the stubs of the battery level test.
set(SDK ${REPO_ROOT}/freeink-sdk/libs/hardware)
rs_add_test(WakeRouteTest
  SOURCES WakeRouteTest.cpp
          ${REPO_ROOT}/lib/hal/HalGPIO.cpp
          ${REPO_ROOT}/lib/hal/HalPowerManager.cpp
          ${REPO_ROOT}/src/readingstats/power/ClockSleep.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp
          ${REPO_ROOT}/src/readingstats/time/ClockPolicy.cpp
          ${SDK}/BatteryMonitor/src/BatteryMonitor.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../clock_policy/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../battery_level/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${REPO_ROOT}/lib/hal
           ${SDK}/BatteryMonitor/include
           ${SDK}/BoardConfig/include
           ${SDK}/PowerManager/include)
target_compile_definitions(WakeRouteTest PRIVATE FREEINK_DEVICE_X4=1 FREEINK_DEVICE_X3=1 ESP_IDF_VERSION_MAJOR=5)
