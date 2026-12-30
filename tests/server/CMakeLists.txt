add_executable(server_tests
  auth_test.cpp
  cors_test.cpp
  defect_response_test.cpp
  etag_test.cpp
  helpers_test.cpp
  location_test.cpp
  options_test.cpp
  remote_access_test.cpp
  request_site_test.cpp
  request_tracing_test.cpp
  schema_error_test.cpp
  server_info_test.cpp
  service_status_test.cpp
  session_error_test.cpp
)
target_link_libraries(server_tests PRIVATE Catch2::Catch2WithMain lazycode_server)

add_test(NAME server_tests COMMAND server_tests)
