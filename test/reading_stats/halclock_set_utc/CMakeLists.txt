# The real lib/hal/HalClock.cpp against host stubs for Arduino, Rtc, WiFi and esp_sntp.
# stubs/ comes first; Logging.h is the harness one.
rs_add_test(HalClockSetUtcTest
  SOURCES HalClockSetUtcTest.cpp ${REPO_ROOT}/lib/hal/HalClock.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs)
