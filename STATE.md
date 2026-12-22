# State

Current milestone: M0 complete; starting M1 (schema, util).

Just finished:
- M0 skeleton: vcpkg manifest mode (vcpkg checkout lives at ../vcpkg, baseline
  a1a481ffa1643ace9c52b416a862a10537467ea1), CMake presets gate/asan/ubsan,
  Catch2 smoke test passing on gate and asan presets.

Next step:
- M1: port packages/schema first (139 rows), starting with the leaf modules that
  others depend on (identifier, schema core, config, llm, message/event types).

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace for builds.
