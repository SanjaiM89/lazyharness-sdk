add_library(lazycode_client STATIC
  service.cpp
  service_version.cpp
  service_timing.cpp
  service_probe.cpp
  client_error.cpp
)
target_include_directories(lazycode_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_client PUBLIC lazycode_schema lazycode_util)
