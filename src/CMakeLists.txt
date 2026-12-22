add_library(lazycode_util STATIC
  util/base64.cpp
  util/bom.cpp
  util/duration.cpp
  util/encode.cpp
  util/hash.cpp
  util/js_text.cpp
  util/path.cpp
  util/text_boundary.cpp
  util/uuid.cpp
)

target_include_directories(lazycode_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lazycode_util PUBLIC nlohmann_json::nlohmann_json OpenSSL::Crypto)
