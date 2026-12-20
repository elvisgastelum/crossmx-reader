# The real chip repair, time-state module and span record against the host stubs. ./stubs/HalClock.h shadows the
# harness one: it adds isAvailable() and a setUtc() that counts its writes.
rs_add_test(ChipRepairTest
  SOURCES ChipRepairTest.cpp
          ${REPO_ROOT}/src/readingstats/time/ChipRepair.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats/time)
