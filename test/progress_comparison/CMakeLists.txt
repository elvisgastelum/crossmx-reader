add_executable(ProgressComparisonTest
  ProgressComparisonTest.cpp
  ${REPO_ROOT}/lib/KOReaderSync/ProgressComparison.cpp
)

target_include_directories(ProgressComparisonTest PRIVATE
  ${REPO_ROOT}/lib/KOReaderSync
)

target_link_libraries(ProgressComparisonTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ProgressComparisonTest)

add_executable(RemotePositionTest
  RemotePositionTest.cpp
  ${REPO_ROOT}/src/sync/RemotePosition.cpp
  ${REPO_ROOT}/lib/KOReaderSync/ProgressComparison.cpp
)

target_include_directories(RemotePositionTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${REPO_ROOT}/lib/KOReaderSync
)

target_link_libraries(RemotePositionTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(RemotePositionTest)
