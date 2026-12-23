add_library(lazycode_protocol STATIC
  api.cpp
  errors.cpp
  groups/command.cpp
  groups/flag.cpp
  groups/form.cpp
  groups/location.cpp
  groups/media.cpp
  groups/migration.cpp
  groups/rpc.cpp
  groups/usage.cpp
)

target_include_directories(lazycode_protocol PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(lazycode_protocol PUBLIC lazycode_schema)
