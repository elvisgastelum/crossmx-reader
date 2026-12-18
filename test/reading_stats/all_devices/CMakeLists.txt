# fillAllDevices() is a template in AllDevicesActivity.h. stubs/ comes first so its
# Activity.h stands in for the device one. FinishedBooksRows.cpp supplies formatDay and
# yearOfDay; StatsParsers.h and StatsPull.h are header-only here. rs_i18n (date/)
# supplies the real generated strings.
rs_add_test(ReadingStatsAllDevicesTest
  SOURCES AllDevicesTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/FinishedBooksRows.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/sync
           ${REPO_ROOT}/src/readingstats/ui
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)
