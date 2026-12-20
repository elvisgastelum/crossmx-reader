# The real SNTP step override, the RTC record behind it and lib/TrustedTime/TrustedTime.cpp, against the
# host stubs of trustedtime_sync/stubs. lib/TrustedTime comes before the harness, so <TrustedTime.h> is the real one.
rs_add_test(TimeStepTest
  SOURCES TimeStepTest.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/SntpStep.cpp
          ${REPO_ROOT}/lib/TrustedTime/TrustedTime.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/lib/TrustedTime
           ${REPO_ROOT}/src/readingstats/time)
