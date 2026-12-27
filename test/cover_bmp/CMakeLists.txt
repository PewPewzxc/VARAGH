add_executable(CoverBmpTest CoverBmpTest.cpp
  ${REPO_ROOT}/lib/JpegToBmpConverter/JpegToBmpConverter.cpp ${REPO_ROOT}/lib/PngToBmpConverter/PngToBmpConverter.cpp
  ${REPO_ROOT}/lib/GfxRenderer/GrayBmpWriter.cpp
  ${REPO_ROOT}/lib/ProgressiveJpeg/ProgressiveJpeg.cpp ${REPO_ROOT}/lib/ProgressiveJpeg/lowzag.c
  ${REPO_ROOT}/lib/miniz/src/InflateStream.cpp ${REPO_ROOT}/lib/miniz/src/miniz_impl.c
  ${REPO_ROOT}/lib/Memory/BuildScratch.cpp)
target_include_directories(CoverBmpTest PRIVATE stubs ../memory_policy/jpeg_decoder_stubs ../memory_policy/stubs
  ${REPO_ROOT}/lib/JpegToBmpConverter ${REPO_ROOT}/lib/PngToBmpConverter ${REPO_ROOT}/lib/GfxRenderer
  ${REPO_ROOT}/lib/ProgressiveJpeg ${REPO_ROOT}/lib/miniz/src ${REPO_ROOT}/lib/Memory ${REPO_ROOT}/lib/MemoryBudget)
target_compile_definitions(CoverBmpTest PRIVATE ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1 BOARD_HAS_PSRAM=1
  COVER_DIR="${CMAKE_CURRENT_LIST_DIR}" CHECKS_JPEG="${CMAKE_CURRENT_LIST_DIR}/../progressive_jpeg/checks.jpg")
target_link_libraries(CoverBmpTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(CoverBmpTest)
