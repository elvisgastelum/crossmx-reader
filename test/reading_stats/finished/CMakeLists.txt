# Finished Books list order, titles, summary and Book Stats rows; Spanish text fit with real fonts.
rs_add_test(ReadingStatsFinishedTest
  SOURCES FinishedBooksRowsTest.cpp
          FinishedBooksFitTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats/ui ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)
target_compile_definitions(ReadingStatsFinishedTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}")
