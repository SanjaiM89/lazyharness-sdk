add_library(lazycode_server STATIC
  auth.cpp
  cors.cpp
  options.cpp
  server_info.cpp
)
target_link_libraries(lazycode_server PUBLIC lazycode_util OpenSSL::Crypto)

add_executable(opencode_server main.cpp)
target_link_libraries(opencode_server PRIVATE lazycode_protocol lazycode_server)
