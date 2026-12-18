# PagedStatsView.cpp and BarChart.cpp need GfxRenderer and are not built here; the tests cover
# the header-only helpers. MenuLabelFitTest measures real built-in fonts with EpdFont.
rs_add_test(ReadingStatsUiTest
  SOURCES PagedStatsViewTest.cpp BarChartTest.cpp MenuRowsTest.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats/ui)

rs_add_test(ReadingStatsMenuLabelFitTest
  SOURCES MenuLabelFitTest.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Utf8)
target_compile_definitions(ReadingStatsMenuLabelFitTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}")
