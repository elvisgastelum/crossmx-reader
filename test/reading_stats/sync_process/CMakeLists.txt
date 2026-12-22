# The order, limit, stop, join and dating rules of the real SyncProcess.cpp. The join, the dating, the network time,
# the held store and the radio stop are fakes in the test file.
rs_add_test(SyncProcessTest
  SOURCES SyncProcessTest.cpp
          ${REPO_ROOT}/src/readingstats/sync/SyncProcess.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../wifi_join/stubs
           ${CMAKE_CURRENT_SOURCE_DIR}/../trustedtime_sync/stubs)
