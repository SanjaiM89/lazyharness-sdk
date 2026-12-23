add_library(lazycode_ai STATIC
  protocols/utils/partial_json.cpp
  utils/json.cpp
)

target_include_directories(lazycode_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_ai PUBLIC lazycode_schema)
