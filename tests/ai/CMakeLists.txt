add_executable(ai_tests
  anthropic_messages_test.cpp
  api_internal_test.cpp
  api_test.cpp
  async_tools_test.cpp
  auth_test.cpp
  endpoint_test.cpp
  errors_test.cpp
  flatten_test.cpp
  executor_test.cpp
  framing_test.cpp
  generation_test.cpp
  gemini_json_schema_test.cpp
  bedrock_cache_test.cpp
  cache_policy_test.cpp
  cache_test.cpp
  client_test.cpp
  cohere_chat_test.cpp
  claude_model_test.cpp
  cost_test.cpp
  effort_updates_test.cpp
  image_sizing_test.cpp
  lifecycle_test.cpp
  loop_steps_test.cpp
  media_test.cpp
  mistral_tool_id_test.cpp
  openai_chat_test.cpp
  openai_freeform_test.cpp
  open_responses_options_test.cpp
  model_test.cpp
  partial_json_test.cpp
  provider_error_body_test.cpp
  response_test.cpp
  provider_error_test.cpp
  provider_test.cpp
  route_protocol_test.cpp
  shared_test.cpp
  text_test.cpp
  tool_history_test.cpp
  tool_schema_projection_test.cpp
  tool_stream_test.cpp
  tool_updates_test.cpp
  utils_test.cpp
)
target_link_libraries(ai_tests PRIVATE Catch2::Catch2WithMain lazycode_ai)
target_include_directories(ai_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_test(NAME ai_tests COMMAND ai_tests)
