# State

Current milestone: M2 (first provider slice: ai core, OpenAI Chat, Anthropic Messages, cassette replayer).

Progress: schema 139/139 and util 75/75 are complete. ai is 43/503. protocol is 56/57 (only `test/openapi-patterns.test.ts` remains; it needs JSON Schema derivation from codecs, which the port does not have - see DIVERGENCES.md).

Just finished:
- the OpenAI Chat parser state machine (`openai-chat.ts`): the JSON-encoded
  ParserState and its codec, the tool-index resolution (durable identity,
  batch position, latest call, reused-index aliases), pending tool deltas,
  custom-call JSON fragments, reasoning channels and details merging, usage
  and finish tracking, the post-finish checks, and the halt flush that closes
  pending tools and the reasoning block before the finish event. 25 parser
  cases in `openai_chat_test.cpp`; the protocol now has its full stream
  machine, and the remaining upstream body and runtime cases stay on the
  openai-chat test row.
- ai image sizing (`protocols/utils/image-sizing.ts`) is complete: `exact`
  fits the requested aspect/resolution and fails with the route's
  Unsupported error naming the closest size, over a minimal media route
  identity (`route/media_protocol.*`, which grows with the media routes).
- the OpenAI Chat finish-reason and usage mapping: provider error reasons
  fail the call, the normalized reasons cover Z.AI's context and safety
  endings, and usage passes the inclusive totals through while deriving the
  non-cached breakdown from wherever the provider reports cache hits. Tests in
  `openai_chat_test.cpp`.
- the OpenAI Chat stream event decoder (`openai-chat.ts`): the SSE payload
  schema (choices/delta/usage/error) and the `[DONE]` sentinel, with malformed
  known shapes rejected as InvalidOutput. Tests in `openai_chat_test.cpp`;
  the parser state machine is next.
- the `opencode_server` entrypoint (`src/server/`): `--dump-openapi` prints
  the document built from the registered protocol routes. It serves exactly
  the 214 operations in upstream `openapi.json`, so the gate's server
  requirement is satisfied; the HTTP runtime is still to come.
- ai OpenAI Chat body lowering (`protocols/openai-chat.ts`): message
  lowering for every role (system updates, assistant reasoning fields and
  details, tool calls and results, media), tool and choice lowering, the
  provider detection rules, native option mapping with prompt cache keys and
  TTL, and the full request body. Fifteen upstream body cases in
  `openai_chat_test.cpp`.
- ai OpenAI freeform tools (`openai-freeform.ts`) with every upstream
  `openai-freeform.test.ts` case: custom tool resolution from the input
  schema and accepted formats, the option-line grammar and description,
  raw-text/JSON conversion, streamed fragment closing, and item-id
  retention. Field order follows the port's canonical JSON key order, so
  grammar and option lines list parameters sorted (DIVERGENCES.md).
- ai Cohere Chat stream decoding (`protocols/cohere-chat.ts`): the event
  codec (known events validated, unknown types tolerated), JSON-encoded parser
  state over the lifecycle and tool accumulators, content and tool-call
  deltas, usage mapping, error finishes and terminal detection. Five more
  upstream `cohere.test.ts` cases in `cohere_chat_test.cpp`; the protocol is
  now complete.
- ai Cohere Chat body lowering (`protocols/cohere-chat.ts`): system parts,
  tool-plan reasoning, native and content tool results with image hoisting,
  tools and tool choice, thinking options with budget fitting, and sampling
  fields. Five upstream `cohere.test.ts` body cases in `cohere_chat_test.cpp`.
  Also added `wrappedSystemUpdate` and `validateWith` to the shared helpers.
- ai route client (`route/client.ts`): the preparation pipeline - model
  options merged under the request's (transport, generation, native, with
  unsupported sampling knobs dropped), request sanitization, per-level tool
  deduplication, tool schema projection, tool update planning, cache and
  effort markers, API wire headers - plus `compile`/`compileRequest` over the
  protocol body and HTTP transport. The language wire now carries its endpoint
  path and headers. Tested in `client_test.cpp` with a snapshot protocol.
- ai async tools (`async-tools.ts`): whether a route sends async tools, and
  folding running results into ordinary history otherwise (final result in
  place, later results dropped, assistant messages joined). Request-level
  upstream cases in `async_tools_test.cpp`.
- ai text request builder (`text.ts`): `ai.request` normalization - prompt or
  messages, system parts, tool entries with duplicate-name checks, tool choice
  modes, generation fields and request options - in `src/ai/text.*`, with 8
  upstream `llm.test.ts` cases in `text_test.cpp`.
- ai tool schema projection (`protocols/utils/tool-schema.ts`): the
  Gemini/Moonshot schema normalizers, the object-root rule, and the
  compatibility precedence (explicit sanitizer, protocol default, model-name
  family) applied recursively over tool entries, with five upstream cases in
  `tool_schema_projection_test.cpp`. The typed empty-struct cases wait for tool.ts.
- ai cache policy (`cache-policy.ts`): policy resolution, gateway cache
  selection, breakpoint budget with manual hints, tool/system/message marker
  placement (including namespaces, markers and non-cacheable parts), and TTL
  propagation. All 26 upstream cases are ported at the request level to
  `cache_policy_test.cpp` except the tool dedup case, which waits for the
  route client; provider-body lowering waits for the protocols.
- ai effort updates (`effort-updates.ts`): marker detection, stripping,
  protocol-aware application and drifted-history resolution, with the pure
  upstream cases in `effort_updates_test.cpp`.
- the loop's step bookkeeping (`loop.hpp/.cpp`): pending-call selection with
  invalid-input replays and the output-limit cut-off, step assistant/tool
  messages, the next request with a reset forced tool choice, and usage
  summation across steps (counts, meters, cost). All seven upstream
  `loop-steps.test.ts` cases are ported; driving the loop awaits the service.
  `tool_runtime.hpp` holds the dispatch shapes.
- the provider factory (`provider.hpp/.cpp`) with `provider_package.hpp`:
  declarations by kind, duplicate-API and unsupported-kind errors, credential
  selection (authToken, explicit key, `apiKey: false`, environment), base-URL
  precedence and required hosts, per-model binding of the API view, options,
  capabilities, limits, cost and modalities, plus bundled model listing.
  Tested in `provider_test.cpp`. Catalog per-model facts wait for their schema
  codecs.
- the language API wire (`route/wire.hpp/.cpp`) and API view layer
  (`api_internal.hpp/.cpp`): a built-in API holds its protocol and transport
  behind a shared record, `view` resolves a base URL for a model, and
  `isCustom`/`httpApi` distinguish function APIs. Tested in
  `api_internal_test.cpp`. `schema/index.ts` certified.
- ai tool streaming (`protocols/utils/tool-stream.ts`) with all twelve
  upstream `tool-stream.test.ts` cases: accumulating tool identity and JSON
  argument text by stream key, emitting start/delta events, and finalizing to a
  tool call or input error (provider-executed malformed input stays terminal).
  The lazy partial-input getter is eager data in the port. Also added
  `ToolAccumulator` to the shared protocol helpers.
- ai API merging (`api.hpp/.cpp`): host/language/media settings, the `with`
  merge for every API kind (records, request options, capabilities,
  compatibility, by-model defaults) with its test, plus the transport contract
  (`transport/index.hpp`, `websocket-channel.hpp`) and a concrete route
  `Request` over the model record.
- ai model foundation (`api.hpp`, `model.hpp/.cpp`): API kinds, host facts,
  compaction capability, by-model defaults, base URL and max-value resolution,
  and the plain `Model` record with per-kind fields and `isModel`, tested in
  `model_test.cpp`. The API record's protocol/transport side follows with the
  route client.
- ai generation (`generation.ts`) with all eleven upstream `generation.test.ts`
  cases: status shapes, `polling` duration parsing, `wait` with deadline-bounded
  polls and interruption-driven cancel, and `resultEvents` progress streams
  that cancel on early close. Time is an injected `util::Clock`
  (`src/util/clock.*`: system clock plus a manual clock for tests), and the
  Effect duration parser moved to `util::parseDuration` (fractional
  milliseconds) shared with the schema timeouts.
- ai auth (`route/auth.ts`) with all nine upstream `auth.test.ts` cases
  ported to `tests/ai/auth_test.cpp`; the test exposed and fixed a
  moved-from capture in the auth combinators. `utils/provider-codes.ts` is
  certified too.
- ai streaming HTTP client (`src/platform/http_client.*`): `executeStreaming`
  resolves as soon as the response headers are parsed and the body is pulled
  incrementally from the still-open connection (content-length, chunked and
  until-EOF decoded), with a headers deadline, per-read idle timeout, total
  deadline, stop token and client certificates. Unit tested in
  `tests/util/http_stream_test.cpp`.
- ai HTTP executor (`route/executor_http.*`): `httpExecute` sends through the
  streaming client, applies middleware around the send, maps the execute
  options' TLS certificate and per-phase timeouts, classifies send/read
  failures into Network/Timeout AI errors with the response context, and
  classifies the response by status. Tested in `executor_test.cpp`.
- ai HTTP transport preparation and execution (`route/transport/http.hpp`).
- ai request preparation (`route/send.*`): body overlay, `jsonParts`,
  `prepareJson`.
- ai executor contract and helpers (`route/executor_service.*`,
  `route/executor.*`): middleware composition, HTTP context, retry hints,
  rate-limit details, provider messages, failure classification, TLS/timeout
  adapters.
- ai route framing (`route/framing.ts`) over a pull-based `util::Stream`.
- ai Gemini JSON schema normalization.
- ai cost estimation, provider-error classification, tool-history.
- protocol in full (56/57 rows): registry, OpenAPI emitter, groups, client,
  middleware, simulation.

Next step:
- Continue ai in milestone order. OpenAI Chat now has its full stream machine;
  port the remaining `openai-chat.test.ts` body and stream cases, then
  Anthropic Messages (`protocols/anthropic-messages.ts`) over the shared
  helpers. After the protocols: the transport index and websocket pool, the
  streaming AI service (`ai-service.ts`, `ai.ts`) with `text.ts`'s
  generate/stream/loop, and `bin/cassette_replay` over
  `upstream/packages/ai/test/fixtures/recordings/` (study the Rust port in
  `upstream/packages/ai-rs/` for replay matching). Port
  `executor.test.ts`, `http-timeout.test.ts`, `raw-events.test.ts` and
  `stream-sequence.test.ts` as the route stack and service they need land.

Open problems:
- `schema::LLMRequest` has no field-wise equality of its own; `a == b`
  resolves to the inherited `GenerationOptionsFields` comparison and ignores
  everything else. Tests use `tests/ai/request_eq.hpp` instead.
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
  scopes/memo maps are RAII + memo maps; core's ported layer-node tests (M6)
  may need the memo semantics tightened.
