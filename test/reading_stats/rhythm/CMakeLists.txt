rs_add_test(ReadingStatsRhythmTest
  SOURCES RhythmModelTest.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats/ui ${REPO_ROOT}/src/readingstats
  LIBS rs_i18n)

# Measures real built-in fonts with EpdFont, like ReadingStatsMenuLabelFitTest.
rs_add_test(ReadingStatsRhythmLabelFitTest
  SOURCES RhythmLabelFitTest.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Utf8)
target_compile_definitions(ReadingStatsRhythmLabelFitTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}")
