# Architecture

C++20 port of the OpenCode agent engine.

## Layout

- `src/` mirrors upstream package names: `src/schema`, `src/util`, `src/ai`,
  `src/core`, `src/protocol`, `src/server`, `src/client`, `src/codemode`,
  `src/plugin`, `src/sdk`, `src/simulation`.
- `src/platform/` holds OS-specific code behind interfaces (PTY, processes,
  file watching, paths).
- `tests/` mirrors `src/` with Catch2 v3 tests; one upstream `it`/`test` becomes
  one `TEST_CASE` with the same name.

## Decisions

- Effect `Effect<A, E, R>` is represented by `asio::awaitable<Result<A, E>>`
  where `Result` is a small variant-based type in `src/util/result.hpp`.
- Services are constructor-injected interfaces; no singletons.
- Scopes/finalizers are RAII objects.
- Streams are async generators or bounded channels with backpressure.
- Cancellation uses Asio cancellation slots plus `std::stop_token`.
- JSON is nlohmann::json; schema structs have explicit `to_json`/`from_json`.
- Build: CMake + Ninja + vcpkg manifest mode. Presets `gate`, `asan`, `ubsan`.

## Build

```
cd port
cmake --preset gate && cmake --build --preset gate && ctest --preset gate
```
