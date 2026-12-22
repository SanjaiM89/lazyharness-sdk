add_library(lazycode_schema STATIC
  codec.cpp
  connection.cpp
  credential.cpp
  event.cpp
  event_log.cpp
  form.cpp
  go_refusal.cpp
  identifier.cpp
  instruction.cpp
  instruction_entry.cpp
  integration.cpp
  llm.cpp
  location.cpp
  model.cpp
  model_compatibility.cpp
  provider.cpp
  session_id.cpp
  tool.cpp
  workspace_id.cpp
)

target_include_directories(lazycode_schema PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_schema PUBLIC nlohmann_json::nlohmann_json)
