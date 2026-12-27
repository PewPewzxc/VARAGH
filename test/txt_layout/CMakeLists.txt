add_executable(TxtLayoutTest TxtLayoutTest.cpp ${REPO_ROOT}/lib/Txt/TxtLayout.cpp)
target_include_directories(TxtLayoutTest PRIVATE ${REPO_ROOT}/lib/Txt)
target_link_libraries(TxtLayoutTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(TxtLayoutTest)
