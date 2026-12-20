# The held session store, with the real page sidecar, session log and log reader behind it. stubs/ comes
# first: its HalStorage adds rename, replaceFile and a power cut. harness/http has the credential store
# ReadingSessionLog.cpp links against.
rs_add_test(HeldSessionsTest
  SOURCES HeldSessionsTest.cpp
          ${REPO_ROOT}/src/readingstats/held/HeldSessions.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/held)
