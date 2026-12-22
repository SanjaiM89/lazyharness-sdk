add_library(lazycode_schema STATIC
  agent.cpp
  artifact.cpp
  automation.cpp
  blob_store.cpp
  codec.cpp
  command.cpp
  connection.cpp
  credential.cpp
  event.cpp
  event_log.cpp
  file_diff.cpp
  form.cpp
  go_refusal.cpp
  identifier.cpp
  instruction.cpp
  instruction_entry.cpp
  integration.cpp
  llm.cpp
  location.cpp
  location_event.cpp
  lsp_event.cpp
  model.cpp
  model_compatibility.cpp
  models_dev.cpp
  permission.cpp
  permission_saved.cpp
  provider.cpp
  pty_ticket.cpp
  reference.cpp
  server_event.cpp
  session_id.cpp
  token_usage.cpp
  tool.cpp
  workspace_id.cpp
)

target_include_directories(lazycode_schema PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_schema PUBLIC nlohmann_json::nlohmann_json lazycode_util)
