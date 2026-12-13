add_executable(BookTextTest
  BookTextTest.cpp
  ${REPO_ROOT}/lib/Epub/Epub/BookText.cpp
  ${REPO_ROOT}/lib/Epub/Epub/htmlEntities.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)

target_include_directories(BookTextTest PRIVATE
  ${REPO_ROOT}/test/section_persistence/stubs
  ${REPO_ROOT}/lib/Epub/Epub
  ${REPO_ROOT}/lib/Utf8
)

target_link_libraries(BookTextTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BookTextTest)
