add_library(lazycode_ai STATIC
  protocols/shared.cpp
  protocols/utils/partial_json.cpp
  route/endpoint.cpp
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
  utils/media_type.cpp
  utils/tool_result.cpp
)

target_include_directories(lazycode_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_ai PUBLIC lazycode_schema)
