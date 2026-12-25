add_executable(sdk_tests
  logging_test.cpp
)
target_link_libraries(sdk_tests PRIVATE Catch2::Catch2WithMain lazycode_sdk)

add_test(NAME sdk_tests COMMAND sdk_tests)
