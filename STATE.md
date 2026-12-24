# State

Current milestone: M2 (AI runtime and provider slice).

Ledger: 2202 rows — 372 DONE, 1828 TODO, 2 EXCLUDED. `python3 tools/gate.py check`
passes; `ai_tests` passes (4698 assertions in 705 cases).

## Just finished
- `provider/openai-compatible-chat.test.ts` (28 cases in
  `tests/ai/openai_compatible_chat_test.cpp`): OpenAI Chat framing now uses
  `sseWithDone()` so frames after `[DONE]` are ignored; usage validation
  accepts provider extra fields (e.g. string `cost`) while still checking
  known numeric/detail fields are nullable numbers; reasoning-only opaque
  replay, Mistral tool bridging, tool-stream and finish mapping verified.
- Embedding stack and Cohere provider: `embedding.ts`, `embedding-client.ts`,
  `protocols/openai-embeddings.ts`, `providers/cohere.ts` (+ chat/embeddings
  entrypoints) and `provider/cohere.test.ts` DONE. New
  `src/ai/embedding.*`, `src/ai/embedding_client.*`,
  `src/ai/protocols/openai_embeddings.*`, `src/ai/providers/cohere.*`,
  embedding inline route in `src/ai/route/media.*` and `route/media_protocol.*`.
  Chunked embedding requests send up to 4 chunks concurrently in input order.
  13 Cohere provider cases (extended `tests/ai/cohere_chat_test.cpp` +
  `tests/ai/cohere_provider_test.cpp`) and 11 embedding/API-media cases
  (`tests/ai/embedding_test.cpp`) pass; those test rows remain TODO only for
  Google/Vertex, Cartesia and decision cases.
- `media.test.ts` (13 cases) and `media-input.test.ts` `Media.make` +
  request plain-media-input cases in `tests/ai/media_test.cpp`: new
  `src/ai/media_io.*` (`bytes`, `base64`, `dataUrl`, `chunks`,
  `materialize`, `file`, `write`) over the request executor with manual
  redirects, cross-origin download-header stripping, typed HTTP errors and
  temp-file atomic writes. Plain media parts now normalize through
  `Media.make` with optional `mediaType`, including sniffed bytes.
  `media.ts`, `media-io.ts` and `media.test.ts` rows DONE.
- `provider/anthropic-compaction.test.ts` (13 cases in
  `tests/ai/anthropic_compaction_test.cpp`): iteration/fallback usage mapping,
  streaming usage merge, compaction lowering/replay headers and body, and
  malformed compaction lifecycle rejection. Null-summary compaction replay now
  emits `"content": null` for the originating provider.
- `provider/anthropic-thinking-binding.test.ts` (18 cases in
  `tests/ai/anthropic_thinking_binding_test.cpp`): Anthropic transport prepare
  now merges required beta headers from the lowered body with caller betas,
  matching upstream thinking-binding defaults, explicit overrides and titles.
- `provider/groq.test.ts` (6 cases in `tests/ai/groq_test.cpp`): Groq options,
  reasoning format/exclusion, parallel tool calls, validation.
- `llm.test.ts` (10 cases in `tests/ai/text_test.cpp`), `raw-events.test.ts`
  (2 cases in `tests/ai/raw_events_test.cpp`), `error-partial.test.ts`
  (6 cases in `tests/ai/error_partial_test.cpp`): portable generation knob
  list, text generate/stream over inputs and built requests, raw frame
  ordering and `AIError.partial` propagation. All three test rows DONE.

## Earlier completed
- `Api.with` and per-model language defaults (`src/ai/api.*`,
  `src/ai/route/wire.cpp`, `src/ai/provider.cpp`, providers): fixed/function
  `ByModel` options/capabilities/compatibility merged through `withLanguage`;
  provider model build resolves by model ID. All 16 upstream `api.test.ts`
  cases ported in `tests/ai/api_make_test.cpp` and
  `tests/ai/api_with_test.cpp`. `api.ts` + `api.test.ts` certified DONE.
- Text runtime (`src/ai/text_runtime.*`, `src/ai/text.hpp`): request prepare,
  `stepStream`, `stream`, `generate`, `text`, `loop`, `collect`,
  `incompleteAnswer`, usage summing; tools/built-request validation and tool
  input error replay; 20 cases in `tests/ai/loop_test.cpp` (upstream
  `loop.test.ts`).
- C++ `TestLLM` harness (`src/ai/testing.*`): queued/fallback responses,
  request snapshots, arrival waits, gates, request transforms, stream/generate
  operations.
- Loop helpers certified DONE (`src/ai/loop.*` + loop tests).

- `Api.make` custom API (`src/ai/api_make.*`), tool model/runtime
  (`src/ai/tool.*`, `src/ai/tool_runtime.*`), streaming runtime
  (`streamRequestWith`, terminal enforcement, raw frames, pricing),
  Cohere Chat, OpenAI freeform, tool updates, providers (Anthropic,
  Anthropic-compatible, DeepSeek, Cerebras, TogetherAI, Groq).
- schema 139/139 and util complete; protocol 56/57; OpenAI Chat
  parser/body/stream, route client preparation, async tools, cache policy,
  effort updates, auth, executor, transport preparation, generation, provider
  factory, API merging, model foundation, server OpenAPI dump.

## Next steps
1. OpenAI provider + OpenAI-compatible provider and protocol rows (Chat,
   Embeddings, Images, Speech, Transcriptions, Decisions), then Cohere
   provider / OpenAIEmbeddings and request-transport tests.
2. Finish `text.ts` compaction: `compact`, `canCompact`, compaction/checkpoint
   request validation; extend TestLLM with compaction responses and `TestAI`.
3. `testing.test.ts`, `tool-runtime.test.ts` runtime cases, and remaining
   tool-updates integration.
4. Complete OpenAI Responses, Gemini and Meta providers/protocols.
5. Replace `opencode_server --dump-openapi` with the real HTTP/SSE/WS runtime
   matching upstream OpenAPI.
6. Continue ledger TODO rows across ai, core, server, plugin, client, sdk,
   codemode and simulation; update this file and the ledger every few units.

## Known gaps / blocked
- Missing JSON Schema derivation from C++ codecs blocks OpenAPI schema
  fidelity and `openapi-patterns.test.ts`; typed C++ tool schemas require
  explicit JSON schemas/custom codecs (`DIVERGENCES.md`).
- `schema::LLMRequest` has no field-wise equality; tests use
  `tests/ai/request_eq.hpp`.
- `SessionEvent` Durable/All unions not ported.
- `opencode_server` has no HTTP/SSE/WS runtime yet (only OpenAPI dump).
- `tool_runtime` lacks interruption signal on `ExecuteContext`; Promise
  execution unsupported.
- fs-util injectable realPath/read failure tests not ported (row TODO).
- 1828 TODO rows remain; continue unit-by-unit.
