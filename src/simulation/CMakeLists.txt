add_library(lazycode_simulation STATIC
  backend/network.cpp
  manifest.cpp
)
target_include_directories(lazycode_simulation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_simulation PUBLIC lazycode_protocol)
