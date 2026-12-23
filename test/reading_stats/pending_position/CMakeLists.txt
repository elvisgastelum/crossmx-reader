# The pending-position store: one book's fetched remote position and Go back, in one binary file replaced through
# Storage.replaceFile. held/stubs gives the storage stub with replaceFile and a power cut. The real session log and
# upload state are linked to show the store never touches their files; upload/stubs gives esp_random.h.
rs_add_test(PendingPositionTest
  SOURCES PendingPositionTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/PendingPosition.cpp
          ${REPO_ROOT}/src/readingstats/sync/UploadState.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../upload/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness  # its PersistableStore.h must shadow the one in lib/Serialization
           ${REPO_ROOT}/lib/Serialization
           ${REPO_ROOT}/src/readingstats/sync)
