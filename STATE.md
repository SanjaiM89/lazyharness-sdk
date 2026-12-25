# State

Current milestone: M2 (AI runtime and provider slice).

Ledger: 2202 rows — 420 DONE, 1780 TODO, 2 EXCLUDED. `python3 tools/gate.py check`
passes; `ai_tests`, `server_tests` and the other suites pass.

## Just finished
- App metadata service (`src/util/app.{hpp,cpp}`, `tests/util/app_test.cpp`):
  `App.make`/`useragent`/`layer`/`configured`/`node`; `src/app.ts` and
  `test/app.test.ts` DONE.
- Core patch test suite (`tests/util/patch_upstream_test.cpp`): all 44 literal
  upstream cases plus the parameterized insertion-order case pass; fixed
  empty `*** Move to:` handling. `patch.test.ts` row DONE.
- Session usage and cost (`src/ai/session_usage.{hpp,cpp}`,
  `tests/ai/session_usage_test.cpp`): `session/usage.ts` and its 3-case test
  row DONE, covering provider-authoritative cost, catalog fallback with
  context tiers and context-sized token storage.
- v1 provider option overlays (`src/util/config_provider_options.*`,
  3-case test): `v1/config/provider-options.ts` DONE.
- Shell result helpers (`src/util/shell_result.{hpp,cpp}`) and background
  result renderer (`src/util/background_result.{hpp,cpp}`): `shell/result.ts`
  (5-case test), `session/background-result.ts` DONE.
- OAuth callback page renderer (`src/util/oauth_page.{hpp,cpp}`,
  `tests/util/oauth_page_test.cpp`): `oauth/page.ts` and its 2-case test row
  DONE.
- Core PTY protocol (`src/util/pty_protocol.{hpp,cpp}`), plus test rows for
  PTY protocol, PTY info schema, config model selection and logging: 5 ledger
  rows DONE. Fixed `isValidShort` to accept slashes in model ids.
- Core MIME detection (`src/util/mime.{hpp,cpp}`, `tests/util/mime_test.cpp`):
  `mime.ts` and `mime.test.ts` DONE (all 6 literal cases plus 13
  parameterized cases); `ai/utils/media_type.cpp` now compiles into
  `lazycode_util` so core utilities can sniff audio/video/ISO-BMFF containers.
- Core utilities (`src/util/{canonical_json,gateway_url,lazy,token,wildcard,
  error_summary,git_executable,private_executable,which}.*`,
  `tests/util/{core_util,error_summary,git_executable,private_executable,
  which}_test.cpp`): 13 ledger rows DONE (9 sources + 4 tests), including
  private executable install and platform-aware Git resolution.
- Server helpers (`src/server/{range,content_headers,media_uri,service_status,
  request_site,pairing}.{hpp,cpp}`, `tests/server/{service_status,request_site,
  helpers}_test.cpp`): byte ranges, download/disposition headers, media-ref
  capability check, lifecycle status and single-use pairing codes; 3
  service-status cases DONE, request-site pure case ported (integration waits
  on HTTP runtime).
- Server options (`src/server/options.{hpp,cpp}`, `tests/server/options_test.cpp`,
  6 cases): AppOptions/ServerOptions validation, ephemeral port 0, CORS
  allowlist and embedder fetch handling.
- Azure Messages (`tests/ai/azure_provider_test.cpp`, 4 cases): Azure provider
  now serves Anthropic Messages at `https://<resource>.services.ai.azure.com/
  anthropic/v1` (or configured baseURL) with `x-api-key` auth, cache policy
  markers and per-request `apiKey` overrides.
- Server foundation (`src/server/{auth,cors,server_info}.{hpp,cpp}`, new
  `server_tests` binary): auth HMAC sessions/file tickets, CORS origin
  allowlists and server-info connection URLs; `auth.test.ts`,
  `cors.test.ts`, `server-info.test.ts` DONE (8 cases).
- `provider/openai-chat.test.ts` (all 99 cases in
  `tests/ai/openai_chat_provider_test.cpp` plus earlier
  `tests/ai/openai_chat_test.cpp`): provider-level OpenAI Chat suite with
  new minimal OpenAI, OpenAI-compatible, xAI and Azure providers plus bundled
  OpenAI catalog (`src/ai/providers/{openai,openai_compatible,xai,azure}.*`,
  `src/ai/providers/catalog/openai.*`). Covers custom reasoning fields,
  structured details replay/stripping/merging, tool streaming, media labels,
  HTTP/provider errors, stream truncation, usage/cost, query/header overlays,
  Azure api-key and OpenAI catalog reasoning defaults, stream prefix
  short-circuit, and standalone/deferred mid-turn system updates. Sources
  remain partial until Responses/Images/Speech/Transcription/Decisions are
  wired.
- `provider/openai-compatible-chat.test.ts` (28 cases) and `provider/cohere.test.ts`
  (13 cases) DONE; OpenAI Chat uses `sseWithDone()` and permissive provider
  extra usage fields.
- Embedding stack + Cohere provider: `embedding.ts`, `embedding-client.ts`,
  `protocols/openai-embeddings.ts`, Cohere provider row and tests pass;
  Google/Vertex, Cartesia and decision cases still block their test rows.

## Earlier completed
- Media I/O and media tests, Anthropic compaction/thinking-binding tests,
  Groq provider, llm/raw-events/error-partial tests, schema 139/139, util,
  protocol 56/57, OpenAI Chat parser/body/stream, route client preparation,
  async tools, cache policy, effort updates, auth, executor, transport
  preparation, generation, provider factory, API merging, model foundation,
  text runtime/loop/TestLLM, tool model/runtime, API merge/custom API,
  Cohere Chat, OpenAI freeform, Anthropic/Anthropic-compatible/DeepSeek/
  Cerebras/TogetherAI providers, server OpenAPI dump.

## Next steps
1. Full OpenAI/OpenAI-compatible/xAI/Azure APIs: Responses, Images, Speech,
   Transcription, Decisions plus provider `.model()` API selection.
2. Finish `text.ts` compaction: `compact`, `canCompact`, checkpoint
   validation; extend TestLLM with compaction responses and `TestAI`.
3. `testing.test.ts`, `tool-runtime.test.ts`, remaining tool-updates and
   `compaction*.test.ts` integration.
4. Complete Responses protocols and Google/Vertex/Meta providers; keyless auth.
5. Replace `opencode_server --dump-openapi` with the real HTTP/SSE/WS runtime
   matching upstream OpenAPI and passing end-to-end SDK tests.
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
- Google/Vertex embeddings, Cartesia/Deepgram/OpenAIDecisions API media,
  compaction test rows, keyless auth and full provider APIs remain TODO.
