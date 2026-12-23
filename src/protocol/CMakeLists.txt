add_library(lazycode_protocol STATIC
  api.cpp
  errors.cpp
  groups/agent.cpp
  groups/command.cpp
  groups/credential.cpp
  groups/config.cpp
  groups/experimental/browser_tunnel.cpp
  groups/debug.cpp
  groups/flag.cpp
  groups/form.cpp
  groups/location.cpp
  groups/machine.cpp
  groups/media.cpp
  groups/model.cpp
  groups/migration.cpp
  groups/project.cpp
  groups/provider.cpp
  groups/rpc.cpp
  groups/skill.cpp
  groups/usage.cpp
  groups/websearch.cpp
)

target_include_directories(lazycode_protocol PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_protocol PUBLIC lazycode_schema)
