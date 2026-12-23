# State

Current milestone: M2 (first provider slice: ai core, OpenAI Chat, Anthropic Messages, cassette replayer). M1 is complete: schema 139/139, util 75/75.

Just finished:
- M1's last rows: the full `tool.ts` contract (freeform formats, content union,
  Tool errors with tags, value schemas, context/calls, durable and idempotent
  executes; the runtime part lives in `src/schema/tool_runtime.hpp` to keep
  `tool.hpp` cycle-free), and the Effect graph glue: `util::layer_node`
  (tagged graph, replacements/mocks, cycle detection, shared memo domains,
  host borrowing), `app_node` tags and `app_node_platform` (filesystem/path
  function tables, fetch/httpClient nodes).
- Earlier in M1: all schema domains and the util runtime adapters (process,
  npm, logging, tracing, observability, OTLP, no-timeout-fetch, HTTP client,
  runtime imports, glob/fs-util, effect-flock).

Next step:
- M2. Start with `upstream/packages/ai/src/` core (ai.ts, ai-service.ts,
  api.ts, apis.ts, model/catalog files), then the OpenAI Chat and Anthropic
  Messages protocols, then `bin/cassette_replay` over
  `upstream/packages/ai/test/fixtures/recordings/` (study the Rust port in
  `upstream/packages/ai-rs/` for replay matching). Add vcpkg deps as needed
  (libcurl, boost-beast, sqlite3, json-schema-validator).

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace.
- Do not run two agent sessions in one workspace: they share build-gate/,
  ledger.tsv and CMakeLists.
- SessionEvent Durable/All payload unions are not ported as types yet; the
  manifest unit should build them from Definitions()/DurableDefinitions().
- Branded upstream strings are std::string aliases; validation lives in
  codecs/functions instead of distinct types (see ARCHITECTURE.md).
- Automation.durationMillis parses Effect-style duration strings locally; move
  it to a shared util when config/warming needs the same parser.
- The layer-node port resolves and validates graphs like upstream, but Effect
  scopes/memo maps are RAII + memo maps; core's ported layer-node tests
  (M6) may need the memo semantics tightened.
