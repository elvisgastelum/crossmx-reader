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

add_executable(WirelessUpdateTest ${WIRELESS_UPDATE_TESTS} ${WIRELESS_UPDATE_SOURCES})
target_compile_definitions(WirelessUpdateTest PRIVATE
  WIRELESS_UPDATE_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/vectors.json")
target_include_directories(WirelessUpdateTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${REPO_ROOT}/src
)
target_link_libraries(WirelessUpdateTest PRIVATE crosspoint_test_common wireless_update_arduinojson GTest::gtest_main)
gtest_discover_tests(WirelessUpdateTest)
