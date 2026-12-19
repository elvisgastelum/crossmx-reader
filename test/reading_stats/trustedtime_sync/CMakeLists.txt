# The real lib/TrustedTime/TrustedTime.cpp against host stubs for Arduino, Preferences and
# esp_sntp. stubs/ comes first so the stubs shadow nothing in lib/; Logging.h is the harness one.
rs_add_test(TrustedTimeSyncTest
  SOURCES TrustedTimeSyncTest.cpp ${REPO_ROOT}/lib/TrustedTime/TrustedTime.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs)
