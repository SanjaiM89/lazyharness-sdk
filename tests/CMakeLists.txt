add_executable(util_tests
  util/abort_test.cpp
  util/activity_calendar_test.cpp
  util/artifact_test.cpp
  util/base64_test.cpp
  util/binary_test.cpp
  util/bom_test.cpp
  util/encode_test.cpp
  util/execute_output_test.cpp
  util/global_roots_test.cpp
  util/global_test.cpp
  util/heap_snapshot_test.cpp
  util/flock_test.cpp
  util/go_models_test.cpp
  util/media_test.cpp
  util/open_test.cpp
  util/patch_test.cpp
  util/path_test.cpp
  util/process_signal_test.cpp
  util/qr_test.cpp
  util/retry_test.cpp
  util/session_mention_test.cpp
  util/session_title_fallback_test.cpp
  util/session_turn_test.cpp
  util/text_boundary_test.cpp
  util/uuid_test.cpp
)
target_link_libraries(util_tests PRIVATE Catch2::Catch2WithMain lazycode_util)
target_compile_definitions(util_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

add_test(NAME util_tests COMMAND util_tests)
add_subdirectory(schema)
