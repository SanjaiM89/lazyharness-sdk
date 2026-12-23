add_library(lazycode_util STATIC
  util/abort.cpp
  util/activity_calendar.cpp
  util/artifact.cpp
  util/app_node.cpp
  util/app_node_platform.cpp
  util/base64.cpp
  util/bom.cpp
  util/clock.cpp
  util/duration.cpp
  util/effect_flock.cpp
  util/encode.cpp
  util/execute_output.cpp
  util/flock.cpp
  util/global.cpp
  util/global_roots.cpp
  util/go_models.cpp
  util/hash.cpp
  util/js_text.cpp
  util/layer_node.cpp
  util/logging.cpp
  util/media.cpp
  util/no_timeout_fetch.cpp
  util/npm.cpp
  util/npm_config.cpp
  util/observability.cpp
  util/open.cpp
  util/otlp.cpp
  util/session_mention.cpp
  util/session_title_fallback.cpp
  util/session_turn.cpp
  util/teardown.cpp
  util/patch.cpp
  util/path.cpp
  util/qr.cpp
  util/fs_util.cpp
  util/glob.cpp
  util/heap_snapshot.cpp
  util/process.cpp
  util/process_signal.cpp
  util/retry.cpp
  util/run_id.cpp
  util/runtime_import.cpp
  util/sse.cpp
  util/stream.cpp
  util/text_boundary.cpp
  util/tracing.cpp
  util/uuid.cpp
  platform/http_client.cpp
  platform/opener_linux.cpp
  platform/spawner_linux.cpp
)

target_include_directories(lazycode_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(utf8proc CONFIG REQUIRED)
find_package(asio CONFIG REQUIRED)
target_link_libraries(lazycode_util PUBLIC nlohmann_json::nlohmann_json OpenSSL::Crypto OpenSSL::SSL utf8proc::utf8proc asio::asio ${CMAKE_DL_LIBS})
add_subdirectory(ai)
add_subdirectory(protocol)
add_subdirectory(server)
add_subdirectory(schema)
