add_library(lazycode_ai STATIC
  protocols/utils/partial_json.cpp
  schema/errors.cpp
  schema/finish.cpp
  schema/options.cpp
  utils/json.cpp
  utils/provider_codes.cpp
  media.cpp
  media_state.cpp
  utils/media_type.cpp
)

target_include_directories(lazycode_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_ai PUBLIC lazycode_schema)
