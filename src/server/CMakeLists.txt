add_library(lazycode_server STATIC
  auth.cpp
  content_headers.cpp
  cors.cpp
  etag.cpp
  media_uri.cpp
  options.cpp
  pairing.cpp
  range.cpp
  remote_access.cpp
  request_site.cpp
  request_tracing.cpp
  server_info.cpp
  service_status.cpp
  handlers/session_error.cpp
  location.cpp
  middleware/defect_response.cpp
  middleware/schema_error.cpp
)
target_link_libraries(lazycode_server PUBLIC lazycode_util lazycode_protocol OpenSSL::Crypto)

add_executable(opencode_server main.cpp)
target_link_libraries(opencode_server PRIVATE lazycode_protocol lazycode_server)
