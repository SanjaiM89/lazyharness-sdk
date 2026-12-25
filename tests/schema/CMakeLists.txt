add_executable(schema_tests
  agent_test.cpp
  artifact_test.cpp
  automation_test.cpp
  blob_store_test.cpp
  compatibility_test.cpp
  config_model_test.cpp
  config_test.cpp
  contract_hygiene_test.cpp
  credential_legacy_test.cpp
  event_manifest_test.cpp
  event_test.cpp
  filesystem_v1_test.cpp
  flag_resolve_test.cpp
  form_test.cpp
  generate_test.cpp
  go_refusal_test.cpp
  identifier_test.cpp
  instructions_test.cpp
  legacy_event_test.cpp
  mcp_test.cpp
  permission_v1_test.cpp
  model_test.cpp
  model_parse_test.cpp
  session_asset_test.cpp
  session_error_test.cpp
  session_event_test.cpp
  session_inbox_test.cpp
  session_legacy_test.cpp
  persistent_pty_test.cpp
  pty_info_schema_test.cpp
  session_context_usage_test.cpp
  session_message_test.cpp
  session_test.cpp
  session_transfer_test.cpp
  session_v1_test.cpp
  tui_event_test.cpp
  token_usage_test.cpp
  tool_test.cpp
  v1_isolation_test.cpp
  vcs_test.cpp
  workspace_id_test.cpp
  worktree_test.cpp
)
target_link_libraries(schema_tests PRIVATE Catch2::Catch2WithMain lazycode_schema)
target_compile_definitions(schema_tests PRIVATE SCHEMA_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../src/schema")

add_test(NAME schema_tests COMMAND schema_tests)
