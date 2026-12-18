# harness/http comes first: its SecureHttpClient.h and KOReaderCredentialStore.h shadow the shared stubs.
rs_add_test(ReadingStatsParsersTest
  SOURCES StatsParsersTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsParsers.cpp
          ${REPO_ROOT}/src/readingstats/sync/StatsSyncClient.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/sync/SyncRequest.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../harness/http ${REPO_ROOT}/src/readingstats/sync)
target_compile_definitions(ReadingStatsParsersTest PRIVATE RS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")
