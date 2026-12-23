# The reader menu entry "Go back to 38%": GoBack over the real pending-position store. The test supplies
# syncEngine::documentId. held/stubs gives the storage stub with replaceFile; rs_i18n the real strings.
rs_add_test(ReaderMenuGoBackTest
  SOURCES GoBackTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/GoBack.cpp
          ${REPO_ROOT}/src/readingstats/sync/PendingPosition.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${REPO_ROOT}/lib/Serialization
           ${REPO_ROOT}/src/readingstats/sync
  LIBS rs_i18n)

rs_add_test(ReaderMenuLabelFitTest
  SOURCES ReaderMenuLabelFitTest.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Utf8)
target_compile_definitions(ReaderMenuLabelFitTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}")
