# fillThisDevice() is a template in ThisDeviceActivity.h. stubs/ comes first so its
# Activity.h stands in for the device one; the cache stubs give HalStorage replaceFile.
# rs_i18n (date/) supplies the real generated strings.
set(RS_CACHE_STUBS ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs)
rs_add_test(ReadingStatsThisDeviceTest
  SOURCES ThisDeviceTest.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${RS_CACHE_STUBS}
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/src/readingstats/ui
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)
