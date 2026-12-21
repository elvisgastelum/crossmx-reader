# The network-time wait over the real TimeSource, against the host stubs of trustedtime_sync/stubs
# (a fake clock that delay() advances, a fake esp_sntp) and the harness TrustedTime.
rs_add_test(NetworkTimeTest
  SOURCES NetworkTimeTest.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats/time)
