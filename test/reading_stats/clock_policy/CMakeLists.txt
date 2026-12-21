# The clock policy with the real board detection: which boards are offered the setting and what the device answer
# follows. The stubs of the wake route and battery level tests stand in for the hardware.
set(SDK ${REPO_ROOT}/freeink-sdk/libs/hardware)
rs_add_test(ClockPolicyTest
  SOURCES ClockPolicyTest.cpp
          ${REPO_ROOT}/src/readingstats/time/ClockPolicy.cpp
          ${REPO_ROOT}/lib/hal/HalGPIO.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp
          ${SDK}/BatteryMonitor/src/BatteryMonitor.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wake_route/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../battery_level/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${REPO_ROOT}/lib/hal
           ${SDK}/BatteryMonitor/include
           ${SDK}/BoardConfig/include
           ${SDK}/PowerManager/include)
target_compile_definitions(ClockPolicyTest PRIVATE FREEINK_DEVICE_X4=1 FREEINK_DEVICE_X3=1 ESP_IDF_VERSION_MAJOR=5)
