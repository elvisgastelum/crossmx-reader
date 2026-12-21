# Sync Behavior default of the real KOReaderCredentialStore, over the real PersistableStore load/save logic and a fake
# SD card. Not rs_add_test: rs_harness would put its KOReaderCredentialStore.h stub ahead of the real header.
# stubs/ comes first: Arduino String, Logging, MD5Builder, base64, ObfuscationUtils and an in-memory HalStorage.
add_executable(KOReaderCredentialDefaultTest
  KOReaderCredentialDefaultTest.cpp
  ${REPO_ROOT}/lib/KOReaderSync/KOReaderCredentialStore.cpp
  ${REPO_ROOT}/lib/Serialization/PersistableStore.cpp
)
target_include_directories(KOReaderCredentialDefaultTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${REPO_ROOT}/lib/KOReaderSync
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/lib/HttpHeader
)
# Lets ArduinoJson read and write the stub String without defining ARDUINO.
target_compile_definitions(KOReaderCredentialDefaultTest PRIVATE ARDUINOJSON_ENABLE_ARDUINO_STRING=1)
target_link_libraries(KOReaderCredentialDefaultTest PRIVATE rs_arduinojson GTest::gtest_main)
gtest_discover_tests(KOReaderCredentialDefaultTest)
