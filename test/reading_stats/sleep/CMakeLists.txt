# SleepStats: the stored stats style, the Sleep Screen option mapping and the
# figures of the Full page. The cache stubs give HalStorage replaceFile for StatsCache.cpp; rs_i18n
# (date/) supplies the real generated strings; EpdFont measures the built-in fonts.
set(RS_CACHE_STUBS ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs)
rs_add_test(ReadingStatsSleepTest
  SOURCES SleepStatsTest.cpp
          ${REPO_ROOT}/src/readingstats/SleepStats.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${RS_CACHE_STUBS}
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)

# applySleepDays() in SleepStyleFull.h: the StatsSource figures on the Full page.
rs_add_test(ReadingStatsSleepDaysTest
  SOURCES SleepDaysTest.cpp
          ${REPO_ROOT}/src/readingstats/SleepStats.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${RS_CACHE_STUBS}
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)

# SleepStyleFull.cpp drawn at both screen shapes. stubs/ holds a GfxRenderer that records the texts and
# SleepDrawFixture.h, which fakes the loaded stats; ../sleep_band draws the band with the same stubs.
rs_add_test(ReadingStatsSleepFullDrawTest
  SOURCES SleepFullDrawTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/SleepStyleFull.cpp
          ${REPO_ROOT}/src/readingstats/ui/HeatMap.cpp
          ${REPO_ROOT}/src/readingstats/StatsSource.cpp
          ${REPO_ROOT}/src/readingstats/SleepStats.cpp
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
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)
