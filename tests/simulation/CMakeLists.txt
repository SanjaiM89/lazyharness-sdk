add_executable(simulation_tests
  network_test.cpp
  openai_test.cpp
  semantics_test.cpp
  manifest_test.cpp
  recording_test.cpp
)
target_link_libraries(simulation_tests PRIVATE Catch2::Catch2WithMain lazycode_simulation)
target_include_directories(simulation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_test(NAME simulation_tests COMMAND simulation_tests)
