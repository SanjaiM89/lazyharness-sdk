add_executable(sdk_tests
  contracts_test.cpp
  logging_test.cpp
)
target_link_libraries(sdk_tests PRIVATE Catch2::Catch2WithMain lazycode_sdk lazycode_client lazycode_protocol)

add_test(NAME sdk_tests COMMAND sdk_tests)
