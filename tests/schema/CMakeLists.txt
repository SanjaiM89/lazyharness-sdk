add_executable(schema_tests
  event_test.cpp
  form_test.cpp
  go_refusal_test.cpp
  identifier_test.cpp
  model_test.cpp
  workspace_id_test.cpp
)
target_link_libraries(schema_tests PRIVATE Catch2::Catch2WithMain lazycode_schema)

add_test(NAME schema_tests COMMAND schema_tests)
