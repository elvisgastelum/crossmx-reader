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

# The real activity and its paged view. stubs/ comes first: it stands in for the renderer,
# input, theme and activity stack. The test fakes the data sources and BarChart.
rs_add_test(ReadingStatsRhythmActivityTest
  SOURCES RhythmActivityTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/RhythmActivity.cpp
          ${REPO_ROOT}/src/readingstats/ui/PagedStatsView.cpp
          ${REPO_ROOT}/src/readingstats/ui/WrapText.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/ui
           ${REPO_ROOT}/lib/EpdFont
  LIBS rs_i18n)
