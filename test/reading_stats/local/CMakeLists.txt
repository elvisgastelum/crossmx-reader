# This device's stats with the held sessions overlaid: the real cache, held store, page sidecar, session log and
# TimeSource/TimeState. stubs come first: the held-store HalStorage (rename, replaceFile), then Arduino, Preferences
# and esp_* for TimeSource.
rs_add_test(ReadingStatsLocalTest
  SOURCES LocalStatsTest.cpp
          ${REPO_ROOT}/src/readingstats/LocalStats.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/time/StepLog.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/time)
