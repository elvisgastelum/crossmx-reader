# The real clock display, time-state module and span record against the host stubs. ./stubs/HalClock.h shadows the
# harness one: it adds isAvailable() and counts the chip-only display calls.
rs_add_test(ClockDisplayTest
  SOURCES ClockDisplayTest.cpp
          ${REPO_ROOT}/src/readingstats/ClockDisplay.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats/time)
