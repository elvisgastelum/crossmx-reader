# The real WifiJoin.cpp (and, with the flag on, NetworkTime.cpp and TimeSource.cpp) against a fake radio, a
# fake credential store and the fake clock of trustedtime_sync/stubs. stubs/ comes first so the fakes win.
set(RS_JOIN_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
                     ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
                     ${REPO_ROOT}/src/readingstats/time)

rs_add_test(WifiJoinTest
  SOURCES WifiJoinTest.cpp
          ${REPO_ROOT}/src/network/WifiJoin.cpp
          ${REPO_ROOT}/src/readingstats/time/NetworkTime.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
  INCLUDES ${RS_JOIN_INCLUDES})

# Flag off: requestNetworkTime() falls back to trustedtime::startSync().
rs_add_test(WifiJoinFlagOffTest
  SOURCES WifiJoinFlagOffTest.cpp ${REPO_ROOT}/src/network/WifiJoin.cpp
  INCLUDES ${RS_JOIN_INCLUDES} READING_STATS 0)
