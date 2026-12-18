# Same declaration as test/plugin_event_budget and lib/BlePageTurner/test, so the first one wins:
# ArduinoJson 7.4.2 as pinned in platformio.ini, headers only.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)
add_library(rs_arduinojson INTERFACE)
target_include_directories(rs_arduinojson SYSTEM INTERFACE ${arduinojson_SOURCE_DIR}/src)

add_library(rs_harness INTERFACE)
# harness must come first: lib/KOReaderSync holds a real KOReaderCredentialStore.h that the stub must shadow.
target_include_directories(rs_harness INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/harness
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/lib/Utf8
  ${REPO_ROOT}/lib/KOReaderSync
)
target_link_libraries(rs_harness INTERFACE crosspoint_test_common rs_arduinojson)
target_compile_definitions(rs_harness INTERFACE CROSSMX_HOST_TEST=1)

add_library(rs_session_log STATIC
  ${REPO_ROOT}/src/sync/ReadingSessionLog.cpp
  ${REPO_ROOT}/src/sync/SyncRequest.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)
target_link_libraries(rs_session_log PUBLIC rs_harness)

function(rs_add_test name)
  cmake_parse_arguments(RS "" "READING_STATS" "SOURCES;INCLUDES;LIBS" ${ARGN})
  if(NOT DEFINED RS_READING_STATS)
    set(RS_READING_STATS 1)
  endif()
  if(NOT RS_READING_STATS STREQUAL "0" AND NOT RS_READING_STATS STREQUAL "1")
    message(FATAL_ERROR "rs_add_test(${name}): READING_STATS must be 0 or 1, got '${RS_READING_STATS}'")
  endif()
  add_executable(${name} ${RS_SOURCES})
  target_compile_definitions(${name} PRIVATE CROSSMX_READING_STATS=${RS_READING_STATS})
  target_include_directories(${name} PRIVATE ${RS_INCLUDES})
  target_link_libraries(${name} PRIVATE rs_harness ${RS_LIBS} GTest::gtest_main)
  gtest_discover_tests(${name})
endfunction()

# A story adds its folder with a CMakeLists.txt calling rs_add_test; no edit here needed.
file(GLOB children RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/*)
list(SORT children)
foreach(child ${children})
  if(NOT child STREQUAL "harness" AND IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/${child}
     AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${child}/CMakeLists.txt)
    add_subdirectory(${child})
  endif()
endforeach()
