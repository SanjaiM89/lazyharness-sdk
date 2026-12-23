# State

Current milestone: M2 (first provider slice: ai core, OpenAI Chat, Anthropic Messages, cassette replayer).

Progress: schema 139/139 and util 75/75 are complete. ai is 24/503. protocol is 56/57 (only `test/openapi-patterns.test.ts` remains; it needs JSON Schema derivation from codecs, which the port does not have - see DIVERGENCES.md).

Just finished:
- ai request preparation (`route/send.ts` body overlay and `jsonParts`: endpoint URL,
  query, authorized headers) with tests; the
  rest of the transport needs the streaming HTTP client.
- ai Gemini JSON schema normalization (`protocols/utils/gemini-json-schema.ts`):
  required-name filtering, boolean exclusive bounds, tuple items, and
  recursive-ref cutting, with unit tests.
- ai executor foundation: the request/response contract
  (`route/executor-service.ts`) with middleware composition and response
  context, and the executor's pure helpers (`route/executor.ts`): retry
  hints from milliseconds, seconds or HTTP dates, OpenAI/Anthropic rate
  limit details, provider messages, and failure classification with HTTP
  diagnostics. Unit tested in `executor_test.cpp`. The fetch/stream executor
  itself waits for the streaming HTTP client.
- ai request-layer foundation: `flattenRequest` in the shared module (namespace
  lowering, provider-safe call names, forced-choice paths, namespace-removal
  bookkeeping) and the `Protocol` contract (`route/protocol.ts`) with its
  make/extend/withNative behaviour, all unit tested in `flatten_test.cpp` and
  `route_protocol_test.cpp`. No ledger rows flipped: their upstream tests are
  integration tests that need the route executor.
- ai cost estimation (`cost.ts` + its test): models.dev v2 pricing with
  condition-gated overrides, multipliers, per-modality units, cache-read and
  cache-write (per-lifetime) prices, reasoning pricing, and the request facts
  (context, service tier, cache TTL, UTC date/day/hour). The `Cost` price
  records gained their `unit` and `overrides` fields and cache write prices
  keep provider order.
- ai provider-error (`provider-error.ts` + its test): failure classification
  (context overflow, payload and media limits, quota, auth, rate limits,
  provider trouble), message extraction from every common error envelope, and
  the retryability guards; all 58 upstream test cases are ported. The port
  also fixed a null dereference in `providerCodes` for array-wrapped bodies
  without an `error` member.
- ai tool-history (`tool-history.ts` + its test): missing local results,
  empty-result normalization, call identity, and held system/effort updates,
  with all eight upstream test cases ported.
- ai route framing (`route/framing.ts`): `sseFraming` with the upstream SSE
  parser semantics (Effect `encoding/Sse`), `sse`, `sseWithDone`, `sseEvents`,
  `lines` and `document`, over a new pull-based `util::Stream` async generator
  (`src/util/stream.hpp`) with UTF-8 `decodeText`, `splitLines` and `mkString`.
  The five upstream `sseFraming` test cases from `schema.test.ts` are ported.
- protocol in full: the error model, the route registry and OpenAPI emitter, every
  group module (all 42 upstream group files), the API aggregation, the client
  surface, middleware identities, the OpenAPI parameter/component helpers with
  their upstream tests, and the simulation contract (JSON-RPC envelope,
  handshake dispatch, frontend/backend models, RPC groups, image/terminal
  surfaces). `protocol_tests` also verifies the port serves every operation in
  upstream's `openapi.json`.
- Earlier: M1's schema and util packages, and the ai foundations (schema data
  model, shared protocol helpers, media asset contract, route endpoint/auth).

Next step:
- Continue ai in milestone order. Remaining core modules (ai-service, ai, api,
  apis, model, cost, cache-policy, effort-updates, loop, generation, ...), the
  protocols (openai-chat, anthropic-messages, ...), the route layer
  (executor, client), then `bin/cassette_replay` over
  `upstream/packages/ai/test/fixtures/recordings/` (study the Rust port in
  `upstream/packages/ai-rs/` for replay matching).

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace.
- A second agent session ran in this workspace earlier and committed ai work
  without ledger updates; its commits are on master. Do not run two sessions in
  one workspace: they share build-gate/, ledger.tsv and CMakeLists.
- JSON Schema is not derived from C++ codecs: the OpenAPI document names
  schemas by identifier. This blocks `openapi-patterns.test.ts` and full
  `opencode_server --dump-openapi` schema fidelity (operations match already).
- SessionEvent Durable/All payload unions are not ported as types yet; the
  manifest unit should build them from Definitions()/DurableDefinitions().
- Branded upstream strings are std::string aliases; validation lives in
  codecs/functions instead of distinct types (see ARCHITECTURE.md).
- Automation.durationMillis parses Effect-style duration strings locally; move
  it to a shared util when config/warming needs the same parser.
- The layer-node port resolves and validates graphs like upstream, but Effect
  scopes/memo maps are RAII + memo maps; core's ported layer-node tests
  (M6) may need the memo semantics tightened.
