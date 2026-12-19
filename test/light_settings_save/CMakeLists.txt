add_executable(LightSettingsSaveTest LightSettingsSaveTest.cpp)

target_include_directories(LightSettingsSaveTest PRIVATE ../../src)

target_link_libraries(LightSettingsSaveTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(LightSettingsSaveTest)
