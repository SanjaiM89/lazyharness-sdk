add_library(lazycode_util STATIC
  util/abort.cpp
  util/activity_calendar.cpp
  util/artifact.cpp
  util/base64.cpp
  util/bom.cpp
  util/duration.cpp
  util/encode.cpp
  util/execute_output.cpp
  util/flock.cpp
  util/global.cpp
  util/global_roots.cpp
  util/go_models.cpp
  util/hash.cpp
  util/js_text.cpp
  util/media.cpp
  util/open.cpp
  util/session_mention.cpp
  util/session_title_fallback.cpp
  util/session_turn.cpp
  util/teardown.cpp
  util/patch.cpp
  util/path.cpp
  util/qr.cpp
  util/heap_snapshot.cpp
  util/process_signal.cpp
  util/retry.cpp
  util/text_boundary.cpp
  util/uuid.cpp
  platform/opener_linux.cpp
)

target_include_directories(lazycode_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(utf8proc CONFIG REQUIRED)
find_package(asio CONFIG REQUIRED)
target_link_libraries(lazycode_util PUBLIC nlohmann_json::nlohmann_json OpenSSL::Crypto utf8proc::utf8proc asio::asio)
add_subdirectory(schema)
