add_executable(ai_tests
  endpoint_test.cpp
  errors_test.cpp
  bedrock_cache_test.cpp
  cache_test.cpp
  claude_model_test.cpp
  image_sizing_test.cpp
  media_test.cpp
  mistral_tool_id_test.cpp
  partial_json_test.cpp
  shared_test.cpp
  tool_updates_test.cpp
  utils_test.cpp
)
target_link_libraries(ai_tests PRIVATE Catch2::Catch2WithMain lazycode_ai)

add_test(NAME ai_tests COMMAND ai_tests)
