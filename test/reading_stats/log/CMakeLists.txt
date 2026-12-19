rs_add_test(ReadingStatsSessionLogReaderTest
  SOURCES SessionLogReaderTest.cpp ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats
  LIBS rs_session_log)
