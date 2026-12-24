# State

Current milestone: M2 (AI runtime and provider slice).

Ledger: 2202 rows — 351 DONE, 1849 TODO, 2 EXCLUDED. `python3 tools/gate.py check`
passes (DONE files exist, no stub markers, DONE upstream tests have matching
`TEST_CASE`s, upstream source/tests are tracked in the ledger).

## Just finished
- `Api.make` custom API (`src/ai/api_make.*`): normalization (flattened tool
  namespaces, chronological system messages as `<system-update>` user text),
  API-key resolution from request/provider/env/authToken, `context.send`
  through executor with caller middleware, terminal-stream enforcement, and
  custom request compilation body; 9 cases in `tests/ai/api_make_test.cpp`.
- Tool model/runtime (`src/ai/tool.*`, `src/ai/tool_runtime.*`): typed/raw
  schemas, codecs, tool result canonicalisation, schema-validated execution and
  concurrency; 17 cases in `tests/ai/tool_runtime_test.cpp`.
- Streaming runtime: `LanguageApi::run` `CustomRun` hook, `streamRequestWith`,
  error mapping, raw frame inclusion, terminal enforcement, halt/complete,
  pricing fold; `generateWith` folding with partial on failure.
- Cohere Chat, OpenAI freeform, tool updates, providers (Anthropic,
  Anthropic-compatible, DeepSeek, Cerebras, TogetherAI, Groq) certified DONE.

## Earlier completed
- schema 139/139 and util complete.
- protocol 56/57 (openapi-patterns blocked on JSON Schema derivation).
- OpenAI Chat parser/body/stream, route client preparation, async tools, cache
  policy, effort updates, auth, executor, transport preparation, generation,
  tool streaming, provider factory, API merging, model foundation, server
  OpenAPI dump.

## Next steps
1. Text runtime: `stepStream`/`stream`/`generate`/`text`/`loop`/`collect`/
   `incompleteAnswer` accepting executable tools; port `text.test.ts` and
   `loop.test.ts` cases; ledger/STATE/commit.
2. C++ `TestLLM` harness (`testing.ts` equivalent) and runtime cases in
   `loop.test.ts`, `tool-runtime.test.ts`, remaining `api.test.ts`.
3. Complete `openai-responses`, Gemini and Meta providers/protocols so
   remaining tool-updates integration cases compile.
4. Replace `opencode_server --dump-openapi` with the real HTTP/SSE/WS runtime
   matching upstream OpenAPI.
5. Continue ledger TODO rows across ai, core, server, plugin, client, sdk,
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
- Full completion impossible in this context: 1849 TODO rows remain.
