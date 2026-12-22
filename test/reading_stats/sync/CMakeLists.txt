# harness/http comes first: its SecureHttpClient.h and KOReaderCredentialStore.h shadow the shared stubs.
set(RS_SYNC_SOURCES
  ${REPO_ROOT}/src/sync/SyncRequest.cpp
  ${REPO_ROOT}/src/readingstats/sync/StatsSyncClient.cpp
  ${REPO_ROOT}/src/readingstats/sync/StatsDeviceId.cpp)
set(RS_SYNC_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http ${REPO_ROOT}/src/readingstats/sync)

rs_add_test(ReadingStatsSyncTransportTest SOURCES SyncTransportTest.cpp ${RS_SYNC_SOURCES} INCLUDES ${RS_SYNC_INCLUDES})
target_compile_definitions(ReadingStatsSyncTransportTest PRIVATE RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")

# Flag off: SyncRequest.cpp builds without the stats member and send() keeps its headers.
rs_add_test(ReadingStatsSyncTransportOffTest SOURCES SyncTransportTest.cpp ${RS_SYNC_SOURCES}
            INCLUDES ${RS_SYNC_INCLUDES} READING_STATS 0)
target_compile_definitions(ReadingStatsSyncTransportOffTest PRIVATE RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")

# The book step of the sync at sleep: the real SyncEngine and SyncOnSleep against a scripted server. Stubs as in
# ../wake_sync, which come first; the extensions, the document id and the progress mapper are fakes in the test file.
rs_add_test(SleepBookStepTest
  SOURCES SleepBookStepTest.cpp
          ${REPO_ROOT}/src/sync/SyncEngine.cpp
          ${REPO_ROOT}/src/sync/SyncOnSleep.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
          ${REPO_ROOT}/src/readingstats/sync/SeenRecords.cpp
          ${REPO_ROOT}/src/readingstats/sync/PendingPosition.cpp
          ${REPO_ROOT}/lib/KOReaderSync/KOReaderSyncClient.cpp
          ${REPO_ROOT}/lib/KOReaderSync/ProgressComparison.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../wake_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http
           ${CMAKE_CURRENT_SOURCE_DIR}/../harness
           ${REPO_ROOT}/lib/Serialization
           ${REPO_ROOT}/lib/Epub
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync)
