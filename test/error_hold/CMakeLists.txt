add_executable(ErrorHoldTest ErrorHoldTest.cpp)
target_include_directories(ErrorHoldTest PRIVATE ${REPO_ROOT}/lib/Logging)
target_link_libraries(ErrorHoldTest PRIVATE GTest::gtest_main)
gtest_discover_tests(ErrorHoldTest)
