# Pins the Cover Grid tab count, icon order and tap-to-item mapping with the
# reading-stats flag on (six tabs) and off (upstream five).
# Stubs for device-only headers live in ../harness/ui and come first on the include path.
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
# One target owns the generation so both tests can build in parallel without racing.
add_custom_target(rs_cover_grid_i18n DEPENDS ${RS_I18N_DIR}/I18nKeys.h)

set(SDK ${REPO_ROOT}/freeink-sdk/libs)
set(RS_COVER_GRID_INCLUDES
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

rs_add_test(ReadingStatsCoverGridTabsTest READING_STATS 1
  SOURCES CoverGridTabsTest.cpp
  INCLUDES ${RS_COVER_GRID_INCLUDES})
rs_add_test(ReadingStatsCoverGridTabsFlagOffTest READING_STATS 0
  SOURCES CoverGridTabsTest.cpp
  INCLUDES ${RS_COVER_GRID_INCLUDES})
foreach(t ReadingStatsCoverGridTabsTest ReadingStatsCoverGridTabsFlagOffTest)
  add_dependencies(${t} rs_cover_grid_i18n)
  # The real BoardConfig.h needs one device; X4 is the resource baseline.
  target_compile_definitions(${t} PRIVATE FREEINK_DEVICE_X4=1)
endforeach()
