# State

Current milestone: M2 (AI runtime and provider slice).

Ledger: 2202 rows — 349 DONE, 1851 TODO, 2 EXCLUDED. `python3 tools/gate.py check`
passes (DONE files exist, no stub markers, DONE upstream tests have matching
`TEST_CASE`s, upstream source/tests are tracked in the ledger).

## Just finished
- `cohere-chat.ts` certified DONE (commit `b9046d7`): native v2 Chat body
  lowering, strict options/usage/event decoding, lifecycle/tool streaming,
  usage/finish mapping; host base URL left to provider. 10 pure cases in
  `tests/ai/cohere_chat_test.cpp`; HTTP-error and incomplete-stream cases await
  the runtime.
- Provider defaults and native hosts: `openai-options.ts`, `deepseek.ts`,
  `cerebras.ts`, `togetherai.ts`, and `groq.ts` certified DONE; protocol API
  records no longer set default base URLs so providers bind the host. Tests in
  `tests/ai/providers_test.cpp`.
- `openai-freeform.ts` certified DONE: resolver, option grammars/description,
  raw/JSON conversion, streaming fragments, metadata and item-ID retention,
  all 16 upstream cases in `tests/ai/openai_freeform_test.cpp`.
- Provider factory (`provider.ts`) certified DONE: catalog decoding for
  capabilities, compatibility, limits, cost, modalities; `provider::entrypoint`;
  metadata-key precedence, auth conflict checks, API/auth fallback.
- Anthropic-compatible and Anthropic providers certified DONE with embedded
  Anthropic model catalog (`src/ai/providers/catalog/anthropic.*`); provider
  tests cover settings mapping, baseURL/auth validation, bundled facts, and
  bearer auth.
- Anthropic Messages (`anthropic-messages.ts`) certified DONE: request body,
  typed options, cache breakpoints, media lowering, SSE decode, full stream
  parser, `protocol()`, `api()`, `compatibleApi()`. All 85 upstream
  `anthropic-messages.test.ts` case names are represented in
  `tests/ai/anthropic_messages_test.cpp` (86 cases total; the extra case is
  `rejects malformed known provider options`). `ai_tests "[anthropic-messages]"`
  passes (890 assertions in 86 cases).
- Meta Messages wrapper (`src/ai/protocols/meta_messages.*`): extends Anthropic
  Messages, hoists tool-result videos after consecutive results, lowers Meta
  `web_search` declarations. Source row DONE; recorded provider test row still
  TODO.
- Tool updates (`src/ai/tool_updates.*`) certified DONE: request-aware
  `ToolUpdateEncoding::placeable`, `planToolUpdates`, flattening, folding and
  mapping. Its upstream test file remains TODO (15 pure cases in
  `tests/ai/tool_updates_test.cpp`; OpenAI Responses/Gemini/loop/cassette cases
  remain).
- Gate script `tools/gate.py` added and green. Fixed old DONE-test mismatches:
  renamed endpoint/loop/qr cases, strengthened endpoint path encoding and poll
  duration case, added cache-policy tool deduplication case. Ported the retry
  real-network reset case (util now complete). fs-util test row remains TODO for
  injectable realPath/read failure coverage.

## Earlier completed
- schema 139/139 and util complete (all package/util rows DONE; real-network reset case added to retry tests).
- protocol 56/57 (only `openapi-patterns.test.ts`, blocked on JSON Schema
  derivation from codecs; see `DIVERGENCES.md`).
- OpenAI Chat parser/body/stream, Cohere Chat, OpenAI freeform, route client
  preparation, async tools, cache policy, effort updates, auth, executor,
  transport preparation, generation, tool streaming, provider factory, API
  merging, model foundation, server OpenAPI dump.

## Next steps
1. Port remaining pure cases in `upstream/packages/ai/test/tool-updates.test.ts`
   (Anthropic placement/cache/protocol-wrapper cases) and mark the test row DONE
   when complete.
2. Complete `openai-responses`, Gemini and Meta providers/protocols so the
   remaining tool-updates integration cases can compile.
3. Build the streaming AI service (`ai-service.ts`, `ai.ts`, `text.ts`
   generate/stream/loop) and cassette replay over
   `upstream/packages/ai/test/fixtures/recordings/`, which unblocks recorded
   provider tests (Anthropic cache, Meta video, etc.).
4. Replace the `opencode_server --dump-openapi` entrypoint with the real
   HTTP/SSE/WS runtime matching upstream OpenAPI.
5. Continue ledger TODO rows across ai, core, server, plugin, client, sdk,
   codemode and simulation; update this file and the ledger every few units.

## Known gaps / blocked
- Missing JSON Schema derivation from C++ codecs blocks OpenAPI schema
  fidelity and `openapi-patterns.test.ts`.
- `schema::LLMRequest` has no field-wise equality; tests use
  `tests/ai/request_eq.hpp`.
- `SessionEvent` Durable/All unions not ported.
- `opencode_server` has no HTTP/SSE/WS runtime yet (only OpenAPI dump).
- fs-util injectable realPath/read failure tests are not ported (their test
  row is TODO).
- Full completion impossible in this context: 1858 TODO rows remain.
