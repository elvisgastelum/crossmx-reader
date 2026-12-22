# HeatMap.h: shades, day layout and grid fit of the 12-week grid. draw() is
# tested below. weekday() comes from StatsMath.cpp.
rs_add_test(ReadingStatsHeatMapTest
  SOURCES HeatMapTest.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats)

# HeatMap.cpp drawn with the recording renderer of ../sleep/stubs.
rs_add_test(ReadingStatsHeatMapDrawTest
  SOURCES HeatMapDrawTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/HeatMap.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../sleep/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8)
