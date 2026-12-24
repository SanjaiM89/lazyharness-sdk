add_executable(server_tests
  auth_test.cpp
  cors_test.cpp
  options_test.cpp
  server_info_test.cpp
)
target_link_libraries(server_tests PRIVATE Catch2::Catch2WithMain lazycode_server)

add_test(NAME server_tests COMMAND server_tests)
