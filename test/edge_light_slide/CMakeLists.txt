add_executable(EdgeLightSlideTest EdgeLightSlideTest.cpp)

target_include_directories(EdgeLightSlideTest PRIVATE ../../src)

target_link_libraries(EdgeLightSlideTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(EdgeLightSlideTest)
