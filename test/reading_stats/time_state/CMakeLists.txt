# The real span record and time-state module against the host stubs of trustedtime_sync/stubs. lib/TrustedTime is
# not on the include path, so <TrustedTime.h> and <HalClock.h> are the harness stubs a test sets through fake::.
rs_add_test(TimeStateTest
  SOURCES TimeStateTest.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats/time)
