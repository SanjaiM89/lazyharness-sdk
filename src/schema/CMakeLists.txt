add_library(lazycode_schema STATIC
  identifier.cpp
)

target_include_directories(lazycode_schema PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_schema PUBLIC nlohmann_json::nlohmann_json)
