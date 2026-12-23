# State

Current milestone: M2 (first provider slice: ai core, OpenAI Chat, Anthropic Messages, cassette replayer).

Progress: schema 139/139 and util 75/75 are complete. ai is 43/503. protocol is 56/57 (only `test/openapi-patterns.test.ts` remains; it needs JSON Schema derivation from codecs, which the port does not have - see DIVERGENCES.md).

Just finished:
- Anthropic Messages request lowering (`anthropic-messages.ts`):
  `decodeOptions` for the typed `native` options (thinking with both budget
  spellings, effort, service tier, speed, metadata, container, inference geo,
  cache control, output config, context management; unknown keys ignored and
  malformed known ones rejected), thinking budget fitting and block binding,
  and the full body: cache breakpoints (tools, system, messages), tools and
  tool choice, system parts, message lowering for every role (native and
  wrapped system updates with placement rules, effort markers, tool updates,
  text/reasoning/redacted thinking, tool calls and results, server tools,
  media blocks with per-part options, compaction replay, parallel tool-result
  batching). 14 upstream body cases in `anthropic_messages_test.cpp`.
- the OpenAI Chat parser state machine (`openai-chat.ts`): the JSON-encoded
  ParserState and its codec, tool-index resolution, pending tool deltas,
  custom-call JSON fragments, reasoning channels and details merging, usage
  and finish tracking, and the halt flush. 25 parser cases in
  `openai_chat_test.cpp`.
- ai image sizing (`protocols/utils/image-sizing.ts`) is complete: `exact`
  fits the requested aspect/resolution and fails with the route's
  Unsupported error naming the closest size.
- the OpenAI Chat finish-reason and usage mapping, and the stream event
  decoder (SSE payload schema and the `[DONE]` sentinel).
- the `opencode_server` entrypoint (`src/server/`): `--dump-openapi` prints
  the document built from the registered protocol routes; it serves exactly
  the 214 operations in upstream `openapi.json`. The HTTP runtime is still
  to come.
- OpenAI Chat body lowering, OpenAI freeform tools (every upstream case),
  Cohere Chat body and stream decoding (protocol complete), the route client
  preparation pipeline with `compile`/`compileRequest`, async tools, the text
  request builder, tool schema projection, cache policy, effort updates, and
  the loop's step bookkeeping.
- the language API wire and API view layer, the provider factory, tool
  streaming (every upstream case), API merging, the model foundation, and
  generation (every upstream case).
- ai auth (every upstream case), the streaming HTTP client, the HTTP
  executor and transport preparation, request preparation, the executor
  contract, route framing, and Gemini JSON schema normalization.
- protocol in full (56/57 rows): registry, OpenAPI emitter, groups, client,
  middleware, simulation.

Next step:
- Finish Anthropic Messages: the SSE event decoder and parser state machine
  (`anthropic-messages.ts` stream half), then `protocol()`/`api()` with the
  beta-header transport, the version header and the `?beta=true` path, plus
  the stream cases from `anthropic-messages.test.ts`.
- Then the remaining openai-chat body and stream cases, the transport index
  and websocket pool, the streaming AI service (`ai-service.ts`, `ai.ts`)
  with `text.ts`'s generate/stream/loop, and `bin/cassette_replay` over
  `upstream/packages/ai/test/fixtures/recordings/` (study the Rust port in
  `upstream/packages/ai-rs/` for replay matching).

Open problems:
- Anthropic tool-update placement depends on the request, but
  `ToolUpdateEncoding::placeable` only takes the message index; the protocol
  currently leaves it unset, so a marker upstream would fold may instead fail
  in lowering. Give the encoding a request-aware placement before the
  tool-update cases.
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
