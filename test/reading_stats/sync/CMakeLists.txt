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
