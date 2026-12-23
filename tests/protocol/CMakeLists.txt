add_executable(protocol_tests
  api_test.cpp
  errors_test.cpp
  event_test.cpp
)
target_link_libraries(protocol_tests PRIVATE Catch2::Catch2WithMain lazycode_protocol)

add_test(NAME protocol_tests COMMAND protocol_tests)
