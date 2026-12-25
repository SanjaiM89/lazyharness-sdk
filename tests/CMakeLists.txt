add_executable(util_tests
  util/abort_test.cpp
  util/activity_calendar_test.cpp
  util/artifact_test.cpp
  util/base64_test.cpp
  util/binary_test.cpp
  util/bom_test.cpp
  util/codemode_input_blocks_test.cpp
  util/client_usage_test.cpp
  util/codemode_fetch_test.cpp
  util/command_test.cpp
  util/command_plugin_test.cpp
  util/database_batch_test.cpp
  util/keyed_mutex_test.cpp
  util/config_markdown_test.cpp
  util/config_variable_test.cpp
  util/config_watch_test.cpp
  util/config_provider_options_test.cpp
  util/core_util_test.cpp
  util/effect_flock_test.cpp
  util/encode_test.cpp
  util/error_summary_test.cpp
  util/git_executable_test.cpp
  util/execute_output_test.cpp
  util/global_roots_test.cpp
  util/global_test.cpp
  util/handoff_signal_test.cpp
  util/heap_snapshot_test.cpp
  util/http_stream_test.cpp
  util/flock_test.cpp
  util/fs_util_test.cpp
  util/glob_test.cpp
  util/go_models_test.cpp
  util/layer_node_test.cpp
  util/layer_node_child_test.cpp
  util/logging_test.cpp
  util/media_test.cpp
  util/mcp_codemode_defaults_test.cpp
  util/mime_test.cpp
  util/no_timeout_fetch_test.cpp
  util/npm_config_test.cpp
  util/npm_test.cpp
  util/observability_test.cpp
  util/open_test.cpp
  util/otlp_test.cpp
  util/oauth_page_test.cpp
  util/private_executable_test.cpp
  util/pty_protocol_test.cpp
  util/pty_ticket_test.cpp
  util/app_test.cpp
  util/patch_test.cpp
  util/patch_upstream_test.cpp
  util/live_text_test.cpp
  util/live_tool_metadata_test.cpp
  util/path_test.cpp
  util/pdf_test.cpp
  util/provider_gateway_test.cpp
  util/process_test.cpp
  util/process_signal_test.cpp
  util/qr_test.cpp
  util/retry_test.cpp
  util/repository_test.cpp
  util/session_environment_test.cpp
  util/shell_result_test.cpp
  util/slug_test.cpp
  util/runtime_import_test.cpp
  util/session_mention_test.cpp
  util/session_title_fallback_test.cpp
  util/session_turn_test.cpp
  util/session_system_prompt_test.cpp
  util/session_inbox_plan_test.cpp
  util/sse_test.cpp
  util/stream_test.cpp
  util/text_boundary_test.cpp
  util/tracing_test.cpp
  util/uuid_test.cpp
  util/which_test.cpp
  util/x25519_test.cpp
)
target_include_directories(util_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(util_tests PRIVATE Catch2::Catch2WithMain lazycode_util)
add_library(runtime_import_fixture SHARED util/runtime_import_fixture.cpp)
set_target_properties(runtime_import_fixture PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(util_tests runtime_import_fixture)

target_compile_definitions(util_tests PRIVATE
  TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  RUNTIME_IMPORT_FIXTURE="$<TARGET_FILE:runtime_import_fixture>")

add_test(NAME util_tests COMMAND util_tests)
add_subdirectory(ai)
add_subdirectory(protocol)
add_subdirectory(schema)
add_subdirectory(sdk)
add_subdirectory(client)
add_subdirectory(server)
add_subdirectory(simulation)
