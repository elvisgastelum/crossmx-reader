# The clock log against the in-memory SD card of held/stubs (it adds the power cut and counts mutations).
# stubs/ comes first for its settable WiFi mode; Logging.h is the harness one.
rs_add_test(DriftLogTest
  SOURCES DriftLogTest.cpp
          ${REPO_ROOT}/src/readingstats/power/DriftLog.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../held/stubs
           ${REPO_ROOT}/src/readingstats/power)
# A version as long as a dev build of a real branch: the commit hash at its end must stay in the line.
target_compile_definitions(DriftLogTest PRIVATE REPO_ROOT_DIR="${REPO_ROOT}" CROSSPOINT_VERSION="2.1.0-dev-APC-1/x4-clock-keeps-time-through-sleep-1a2b3c4d")
