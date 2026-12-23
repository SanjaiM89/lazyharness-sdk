add_library(lazycode_protocol STATIC
  api.cpp
  errors.cpp
  groups/agent.cpp
  groups/artifact.cpp
  groups/automation.cpp
  groups/blob.cpp
  groups/job.cpp
  groups/push.cpp
  groups/space.cpp
  groups/vcs.cpp
  groups/command.cpp
  groups/credential.cpp
  groups/config.cpp
  groups/experimental/browser_tunnel.cpp
  groups/debug.cpp
  groups/event.cpp
  groups/fs.cpp
  groups/message.cpp
  groups/reference.cpp
  groups/voice.cpp
  groups/generate.cpp
  groups/integration.cpp
  groups/mcp.cpp
  groups/permission.cpp
  groups/persistent_pty.cpp
  groups/pty.cpp
  groups/flag.cpp
  groups/form.cpp
  groups/location.cpp
  groups/machine.cpp
  groups/media.cpp
  groups/model.cpp
  groups/migration.cpp
  groups/project.cpp
  groups/plugin.cpp
  groups/provider.cpp
  groups/rpc.cpp
  groups/server.cpp
  groups/shell.cpp
  groups/skill.cpp
  groups/usage.cpp
  groups/worktree.cpp
  groups/websearch.cpp
)

target_include_directories(lazycode_protocol PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_protocol PUBLIC lazycode_schema)
