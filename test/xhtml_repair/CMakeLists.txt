find_package(EXPAT REQUIRED)

add_executable(XhtmlRepairTest
  XhtmlRepairTest.cpp
  ${REPO_ROOT}/lib/Epub/Epub/parsers/XhtmlRepairStream.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)

target_include_directories(XhtmlRepairTest PRIVATE
  ${REPO_ROOT}/test/chapter_html_slim_parser/stubs
  ${REPO_ROOT}/lib/Epub/Epub/parsers
  ${REPO_ROOT}/lib/Utf8
)

target_link_libraries(XhtmlRepairTest PRIVATE
  crosspoint_test_common
  EXPAT::EXPAT
  GTest::gtest_main
)

gtest_discover_tests(XhtmlRepairTest)
