add_executable(schema_tests
  identifier_test.cpp
)
target_link_libraries(schema_tests PRIVATE Catch2::Catch2WithMain lazycode_schema)

add_test(NAME schema_tests COMMAND schema_tests)
