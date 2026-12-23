# The seen-records store: the last progress record per book, in one binary file replaced through
# Storage.replaceFile. held/stubs gives the storage stub with replaceFile and a power cut.
rs_add_test(SeenRecordsTest
  SOURCES SeenRecordsTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/SeenRecords.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${REPO_ROOT}/src/readingstats/sync)
