rs_add_test(ReadingStatsPagesTest
  SOURCES PagesTest.cpp
          ${REPO_ROOT}/src/activities/reader/ReaderSession.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
  INCLUDES ${REPO_ROOT}/src/activities/reader ${REPO_ROOT}/src/readingstats)
