find_package(EXPAT REQUIRED)

add_executable(StylesheetLinksTest
  StylesheetLinksTest.cpp
  ${REPO_ROOT}/lib/Epub/Epub/parsers/StylesheetLinks.cpp
  ${REPO_ROOT}/lib/FsHelpers/FsHelpers.cpp
  ${REPO_ROOT}/lib/FsHelpers/NaturalSort.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)

target_include_directories(StylesheetLinksTest PRIVATE
  ${REPO_ROOT}/test/fs_helpers/stubs
  ${REPO_ROOT}/lib/Epub/Epub/parsers
  ${REPO_ROOT}/lib/FsHelpers
  ${REPO_ROOT}/lib/Utf8
)

target_link_libraries(StylesheetLinksTest PRIVATE
  crosspoint_test_common
  EXPAT::EXPAT
  GTest::gtest_main
)

gtest_discover_tests(StylesheetLinksTest)
