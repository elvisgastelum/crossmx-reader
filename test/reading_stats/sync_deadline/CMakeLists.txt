# harness/http comes first: its SecureHttpClient.h and KOReaderCredentialStore.h shadow the shared stubs.
# This folder's HalMemory.h adds the ESP object that KOReaderSyncClient.cpp reads.
set(RS_DEADLINE_SOURCES
  ${REPO_ROOT}/src/sync/SyncRequest.cpp
  ${REPO_ROOT}/lib/KOReaderSync/KOReaderSyncClient.cpp)
set(RS_DEADLINE_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http ${CMAKE_CURRENT_SOURCE_DIR})

rs_add_test(ReadingStatsSyncDeadlineTest SOURCES SyncDeadlineTest.cpp ${RS_DEADLINE_SOURCES}
            INCLUDES ${RS_DEADLINE_INCLUDES})

# Flag off: SyncRequest has no exchange(); the deadline behaves the same.
rs_add_test(ReadingStatsSyncDeadlineOffTest SOURCES SyncDeadlineTest.cpp ${RS_DEADLINE_SOURCES}
            INCLUDES ${RS_DEADLINE_INCLUDES} READING_STATS 0)
