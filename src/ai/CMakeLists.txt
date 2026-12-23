add_library(lazycode_ai STATIC
  api.cpp
  api_internal.cpp
  model.cpp
  protocols/shared.cpp
  protocols/utils/bedrock_cache.cpp
  protocols/utils/gemini_json_schema.cpp
  protocols/utils/cache.cpp
  protocols/utils/claude_model.cpp
  protocols/utils/image_sizing.cpp
  protocols/utils/mistral_tool_id.cpp
  protocols/utils/partial_json.cpp
  route/endpoint.cpp
  route/credential.cpp
  route/auth.cpp
  route/executor.cpp
  route/executor_http.cpp
  route/executor_service.cpp
  route/framing.cpp
  route/send.cpp
  route/wire.cpp
  route/transport/websocket_channel.cpp
  headers.cpp
  auth_source.cpp
  generation.cpp
  provider.cpp
  cost.cpp
  schema/errors.cpp
  schema/events.cpp
  schema/finish.cpp
  schema/messages.cpp
  schema/options.cpp
  schema/tools.cpp
  utils/json.cpp
  utils/provider_codes.cpp
  media.cpp
  media_state.cpp
  provider_error.cpp
  secret.cpp
  tool_history.cpp
  utils/bytes.cpp
  utils/media_type.cpp
  utils/sanitize.cpp
  utils/tool_result.cpp
)

target_include_directories(lazycode_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_ai PUBLIC lazycode_schema)
