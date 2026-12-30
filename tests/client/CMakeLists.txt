add_executable(client_tests
  service_test.cpp
  client_error_test.cpp
  worktree_test.cpp
)
target_link_libraries(client_tests PRIVATE Catch2::Catch2WithMain lazycode_client lazycode_schema)

add_test(NAME client_tests COMMAND client_tests)
