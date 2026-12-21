# The real lib/hal/HalPowerManager.cpp and the SDK's real BatteryMonitor.cpp and BoardConfig.h
# against host stubs for Arduino, FreeRTOS, ESP-IDF and the input driver. stubs/ comes first;
# Logging.h is the harness one.
set(SDK ${REPO_ROOT}/freeink-sdk/libs/hardware)
rs_add_test(BatteryLevelTest
  SOURCES BatteryLevelTest.cpp
          ${REPO_ROOT}/lib/hal/HalPowerManager.cpp
          ${SDK}/BatteryMonitor/src/BatteryMonitor.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${REPO_ROOT}/lib/hal
           ${SDK}/BatteryMonitor/include
           ${SDK}/BoardConfig/include
           ${SDK}/PowerManager/include)
# The real BoardConfig.h needs one device; X4 is the board with the ADC battery path.
target_compile_definitions(BatteryLevelTest PRIVATE FREEINK_DEVICE_X4=1 ESP_IDF_VERSION_MAJOR=5)
