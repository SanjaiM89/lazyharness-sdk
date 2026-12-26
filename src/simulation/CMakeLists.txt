add_library(lazycode_simulation STATIC
  backend/network.cpp
  backend/openai.cpp
  frontend/semantics.cpp
  manifest.cpp
  recording.cpp
)
target_include_directories(lazycode_simulation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_simulation PUBLIC lazycode_protocol)
