# Compiles the unchanged Home and theme headers on the host. Stubs for device-only
# headers live in ../harness/ui and come first on the include path.
set(RS_UI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../harness/ui)

# I18n.h includes the generated I18nKeys.h; generate it into the build tree. I18n.h is
# copied next to it so a stale lib/I18n/I18nKeys.h from a firmware build cannot shadow it.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(RS_I18N_DIR ${CMAKE_CURRENT_BINARY_DIR}/i18n)
file(GLOB RS_TRANSLATIONS CONFIGURE_DEPENDS ${REPO_ROOT}/lib/I18n/translations/*.yaml)
add_custom_command(
  OUTPUT ${RS_I18N_DIR}/I18nKeys.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${RS_I18N_DIR}
  COMMAND ${Python3_EXECUTABLE} ${REPO_ROOT}/scripts/gen_i18n.py ${REPO_ROOT}/lib/I18n/translations ${RS_I18N_DIR}
  DEPENDS ${REPO_ROOT}/scripts/gen_i18n.py ${RS_TRANSLATIONS}
  WORKING_DIRECTORY ${REPO_ROOT}
  VERBATIM)
configure_file(${REPO_ROOT}/lib/I18n/I18n.h ${RS_I18N_DIR}/I18n.h COPYONLY)

set(SDK ${REPO_ROOT}/freeink-sdk/libs)
rs_add_test(ReadingStatsHomeThemeHeadersTest
  SOURCES HomeThemeHeadersTest.cpp ${RS_I18N_DIR}/I18nKeys.h
  INCLUDES
    ${RS_UI_DIR}
    # These dirs come before rs_harness's, so list harness again ahead of lib/hal
    # or the real lib/hal/HalStorage.h wins over the stub.
    ${RS_UI_DIR}/..
    ${RS_I18N_DIR}
    ${REPO_ROOT}/lib/BlePageTurner/include
    ${REPO_ROOT}/lib/EpdFont
    ${REPO_ROOT}/lib/Epub
    ${REPO_ROOT}/lib/GfxRenderer
    ${REPO_ROOT}/lib/hal
    ${SDK}/assets/Icons/include
    ${SDK}/display/FreeInkDisplay/include
    ${SDK}/hardware/BoardConfig/include
    ${SDK}/network/BleKeyboardHost/include
    ${SDK}/ui/FreeInkUI/include)
# The real BoardConfig.h needs one device; X4 is the resource baseline.
target_compile_definitions(ReadingStatsHomeThemeHeadersTest PRIVATE FREEINK_DEVICE_X4=1)
