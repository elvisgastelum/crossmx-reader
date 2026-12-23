# PagedStatsView.cpp and BarChart.cpp need GfxRenderer and are not built here; the tests cover
# the header-only helpers. MenuLabelFitTest measures real built-in fonts with EpdFont.
rs_add_test(ReadingStatsUiTest
  SOURCES PagedStatsViewTest.cpp BarChartTest.cpp MenuRowsTest.cpp HubFocusTest.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats/ui)

rs_add_test(ReadingStatsMenuLabelFitTest
  SOURCES MenuLabelFitTest.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Utf8)
target_compile_definitions(ReadingStatsMenuLabelFitTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}")

# The Clock screen model against the host stubs. ./clock_display/stubs shadows the harness HalClock (isAvailable()).
rs_add_test(ClockSetModelTest
  SOURCES ClockSetModelTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/ClockSetModel.cpp
          ${REPO_ROOT}/src/readingstats/ClockDisplay.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeSource.cpp
          ${REPO_ROOT}/src/readingstats/time/TimeState.cpp
          ${REPO_ROOT}/src/readingstats/time/ManualClock.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../clock_display/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs
           ${REPO_ROOT}/src/readingstats/time
           ${REPO_ROOT}/src/readingstats/ui
  LIBS rs_i18n)

# ReadingStatsMenuView.cpp: the hub's texts, layout and drawing, with the recording renderer of ../sleep/stubs.
rs_add_test(ReadingStatsHubViewTest
  SOURCES HubViewTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/ReadingStatsMenuView.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/ui/HeatMap.cpp
          ${REPO_ROOT}/src/readingstats/ui/WrapText.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../sleep/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)

# ReadingStatsMenuHeader.cpp: the sync icon in the hub header, drawn and routed by the real SDK header and frame.
rs_add_test(ReadingStatsHubHeaderTest
  SOURCES HubHeaderTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/ReadingStatsMenuHeader.cpp
          ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include
           ${REPO_ROOT}/freeink-sdk/libs/assets/Icons/include
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)
