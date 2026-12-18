# Real I18n strings for the date tests. The generated files are gitignored, so they are
# produced here in the build tree. I18n.h and I18n.cpp are copied next to them so a stale
# lib/I18n/I18nKeys.h from a firmware build cannot shadow the fresh one.
# FR has no STR_RS_* keys and checks the English fallback.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(RS_I18N_DIR ${CMAKE_CURRENT_BINARY_DIR}/i18n)
file(GLOB RS_I18N_YAML CONFIGURE_DEPENDS ${REPO_ROOT}/lib/I18n/translations/*.yaml)
add_custom_command(
  OUTPUT ${RS_I18N_DIR}/I18nKeys.h ${RS_I18N_DIR}/I18nStrings.h ${RS_I18N_DIR}/I18nStrings.cpp
  COMMAND ${Python3_EXECUTABLE} ${REPO_ROOT}/scripts/gen_i18n.py ${REPO_ROOT}/lib/I18n/translations ${RS_I18N_DIR}
          --builtin-langs en,es,fr
  DEPENDS ${REPO_ROOT}/scripts/gen_i18n.py ${RS_I18N_YAML}
  WORKING_DIRECTORY ${REPO_ROOT}
  VERBATIM)
configure_file(${REPO_ROOT}/lib/I18n/I18n.h ${RS_I18N_DIR}/I18n.h COPYONLY)
configure_file(${REPO_ROOT}/lib/I18n/I18n.cpp ${RS_I18N_DIR}/I18n.cpp COPYONLY)

add_library(rs_i18n STATIC ${RS_I18N_DIR}/I18n.cpp ${RS_I18N_DIR}/I18nStrings.cpp)
target_include_directories(rs_i18n BEFORE PUBLIC ${RS_I18N_DIR})

rs_add_test(ReadingStatsDateFormatTest
  SOURCES DateFormatTest.cpp ${REPO_ROOT}/src/readingstats/DateFormat.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats
  LIBS rs_i18n)
