add_executable(TcpDontFragmentTest TcpDontFragmentTest.cpp)

target_include_directories(TcpDontFragmentTest PRIVATE
  ${REPO_ROOT}/src
)

target_link_libraries(TcpDontFragmentTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(TcpDontFragmentTest)
