# Same declaration as test/plugin_event_budget and test/reading_stats, so the first one wins:
# ArduinoJson 7.4.2 as pinned in platformio.ini, headers only.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)
add_library(wireless_update_arduinojson INTERFACE)
target_include_directories(wireless_update_arduinojson SYSTEM INTERFACE ${arduinojson_SOURCE_DIR}/src)

# New *Test.cpp and src/wirelessupdate/*.cpp files are picked up without an edit here.
# *Device.cpp files need the ESP32 SDK and only build in the firmware.
file(GLOB WIRELESS_UPDATE_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*Test.cpp)
file(GLOB WIRELESS_UPDATE_SOURCES CONFIGURE_DEPENDS ${REPO_ROOT}/src/wirelessupdate/*.cpp)
list(FILTER WIRELESS_UPDATE_SOURCES EXCLUDE REGEX "Device\\.cpp$")

# FirmwareBoardTag.cpp includes BoardConfig.h only for the device flags, which are set here instead.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/stubs/BoardConfig.h "")

# The build's own size cap, so the test fails when the intake's copy drifts.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${REPO_ROOT}/scripts/firmware_size_guard.py)
file(STRINGS ${REPO_ROOT}/scripts/firmware_size_guard.py FIRMWARE_SIZE_CAP_LINE REGEX "^FIRMWARE_SIZE_CAP = [0-9]+$")
string(REGEX REPLACE "[^0-9]" "" BUILD_FIRMWARE_SIZE_CAP "${FIRMWARE_SIZE_CAP_LINE}")

add_executable(WirelessUpdateTest ${WIRELESS_UPDATE_TESTS} ${WIRELESS_UPDATE_SOURCES}
  ${REPO_ROOT}/src/network/FirmwareBoardTag.cpp)
target_compile_definitions(WirelessUpdateTest PRIVATE
  CROSSMX_WIRELESS_UPDATE=1
  FREEINK_DEVICE_X4=1
  BUILD_FIRMWARE_SIZE_CAP=${BUILD_FIRMWARE_SIZE_CAP}
  WIRELESS_UPDATE_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/vectors.json")
target_include_directories(WirelessUpdateTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_BINARY_DIR}/stubs
  ${REPO_ROOT}/src
)
target_link_libraries(WirelessUpdateTest PRIVATE crosspoint_test_common wireless_update_arduinojson GTest::gtest_main)
gtest_discover_tests(WirelessUpdateTest)
