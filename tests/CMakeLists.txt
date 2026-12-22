add_executable(smoke_test smoke_test.cpp)
target_link_libraries(smoke_test PRIVATE Catch2::Catch2WithMain nlohmann_json::nlohmann_json)

add_test(NAME smoke_test COMMAND smoke_test)
