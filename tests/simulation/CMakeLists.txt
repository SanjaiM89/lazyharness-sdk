add_executable(simulation_tests
  network_test.cpp
  manifest_test.cpp
)
target_link_libraries(simulation_tests PRIVATE Catch2::Catch2WithMain lazycode_simulation)

add_test(NAME simulation_tests COMMAND simulation_tests)
