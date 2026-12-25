add_executable(protocol_tests
  api_test.cpp
  errors_test.cpp
  openapi_test.cpp
  session_test.cpp
  simulation_test.cpp
  simulation_protocol_test.cpp
  event_test.cpp
)
target_compile_definitions(protocol_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")
target_link_libraries(protocol_tests PRIVATE Catch2::Catch2WithMain lazycode_protocol)

add_test(NAME protocol_tests COMMAND protocol_tests)
