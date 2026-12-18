# Checks the Home menu paging in every list theme (rows per page, page split, hint area).
# The i18n headers come from the sibling `home` folder, which owns rs_home_i18n. It is added
# first because test/reading_stats/CMakeLists.txt adds subfolders in sorted order.
set(RS_UI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../harness/ui)
set(RS_I18N_DIR ${CMAKE_CURRENT_BINARY_DIR}/../home/i18n)

set(SDK ${REPO_ROOT}/freeink-sdk/libs)
set(RS_LAYOUT_INCLUDES
  ${RS_UI_DIR}
  ${RS_UI_DIR}/..
  ${RS_I18N_DIR}
  ${REPO_ROOT}/lib/BlePageTurner/include
  ${REPO_ROOT}/lib/EpdFont
  ${REPO_ROOT}/lib/EpdFont/builtinFonts
  ${REPO_ROOT}/lib/Epub
  ${REPO_ROOT}/lib/GfxRenderer
  ${REPO_ROOT}/lib/hal
  ${SDK}/assets/Icons/include
  ${SDK}/display/FreeInkDisplay/include
  ${SDK}/hardware/BoardConfig/include
  ${SDK}/network/BleKeyboardHost/include
  ${SDK}/ui/FreeInkUI/include)

rs_add_test(ReadingStatsHomeLayoutTest READING_STATS 1
  SOURCES HomeMenuLayoutTest.cpp
  INCLUDES ${RS_LAYOUT_INCLUDES})
add_dependencies(ReadingStatsHomeLayoutTest rs_home_i18n)
# The real BoardConfig.h needs one device; X4 is the resource baseline.
target_compile_definitions(ReadingStatsHomeLayoutTest PRIVATE FREEINK_DEVICE_X4=1)
