add_library(lazycode_sdk STATIC
  logging.cpp
)
target_include_directories(lazycode_sdk PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_sdk PUBLIC lazycode_util)
