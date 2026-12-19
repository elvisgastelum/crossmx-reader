# HeaderDate.cpp needs device globals and is not built here; the tests cover the pure helpers in
# HeaderDate.h. The fit test measures the real status font with EpdFont.
rs_add_test(ReadingStatsHeaderDateTest
  SOURCES HeaderDateTest.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Utf8
           ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include)
target_compile_definitions(ReadingStatsHeaderDateTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}")
