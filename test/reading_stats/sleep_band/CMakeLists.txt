# SleepStyleBand.h: the text of the band sleep screens (cover or custom image) per case. Same
# sources as sleep/ for fillFullPage(); EpdFont measures the built-in fonts.
set(RS_CACHE_STUBS ${CMAKE_CURRENT_SOURCE_DIR}/../cache/stubs)
rs_add_test(ReadingStatsSleepBandTest
  SOURCES SleepBandTest.cpp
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

# SleepStyleBand.cpp drawn at both screen shapes, with the recording renderer of ../sleep/stubs.
rs_add_test(ReadingStatsSleepBandDrawTest
  SOURCES SleepBandDrawTest.cpp
          ${REPO_ROOT}/src/readingstats/ui/SleepStyleBand.cpp
          ${REPO_ROOT}/src/readingstats/StatsSource.cpp
          ${REPO_ROOT}/src/readingstats/SleepStats.cpp
          ${REPO_ROOT}/src/readingstats/DateFormat.cpp
          ${REPO_ROOT}/src/readingstats/StatsCache.cpp
          ${REPO_ROOT}/src/readingstats/StatsMath.cpp
          ${REPO_ROOT}/src/readingstats/SessionLogReader.cpp
          ${REPO_ROOT}/src/readingstats/PageSidecar.cpp
          ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
          ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../sleep/stubs
           ${RS_CACHE_STUBS}
           ${REPO_ROOT}/src/readingstats
           ${REPO_ROOT}/lib/EpdFont
           ${REPO_ROOT}/lib/Utf8
  LIBS rs_i18n)
