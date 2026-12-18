# HeatMap.h: shades, day layout and grid fit of the 12-week grid. draw() needs
# GfxRenderer and is not built here. weekday() comes from StatsMath.cpp.
rs_add_test(ReadingStatsHeatMapTest
  SOURCES HeatMapTest.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats)
