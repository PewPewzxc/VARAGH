add_executable(OnlineDictionaryTextTest
  OnlineDictionaryTextTest.cpp
  ${REPO_ROOT}/src/util/OnlineDictionaryText.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)
target_include_directories(OnlineDictionaryTextTest PRIVATE ${REPO_ROOT}/lib/Utf8)
target_link_libraries(OnlineDictionaryTextTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(OnlineDictionaryTextTest)
