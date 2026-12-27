add_executable(ProgressiveJpegTest ProgressiveJpegTest.cpp
  ${REPO_ROOT}/lib/ProgressiveJpeg/ProgressiveJpeg.cpp ${REPO_ROOT}/lib/ProgressiveJpeg/lowzag.c
  ${REPO_ROOT}/lib/Epub/Epub/converters/JpegToFramebufferConverter.cpp
  ${REPO_ROOT}/lib/Epub/Epub/converters/ImageToFramebufferDecoder.cpp
  ${REPO_ROOT}/lib/Epub/Epub/converters/ToneMappedImage.cpp)
target_include_directories(ProgressiveJpegTest PRIVATE ../memory_policy/jpeg_decoder_stubs ../memory_policy/stubs
  ${REPO_ROOT}/lib/ProgressiveJpeg ${REPO_ROOT}/lib/Epub/Epub/converters ${REPO_ROOT}/lib/Epub ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/lib/MemoryBudget)
target_compile_definitions(ProgressiveJpegTest PRIVATE ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1 BOARD_HAS_PSRAM=1
  JPEG_FIXTURE="${CMAKE_CURRENT_LIST_DIR}/checks.jpg")
target_link_libraries(ProgressiveJpegTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(ProgressiveJpegTest)
