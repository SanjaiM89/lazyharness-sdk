# State

Current milestone: M2 (AI runtime and provider slice).

Ledger: 2202 rows — 475 DONE, 1725 TODO, 2 EXCLUDED. `python3 tools/gate.py check`
passes; util/schema/ai/server suites pass.

## Just finished
- Simulation protocol suite (`tests/protocol/simulation_protocol_test.cpp`):
  all 17 cases for JSON-RPC outcomes, backend notifications, handshake, surfaces,
  semantic snapshots, and tool lifecycle; fixed response oneOf + capability order.
- Simulation OpenAI route (`src/simulation/backend/openai.{hpp,cpp}`,
  `tests/simulation/openai_test.cpp`): provider-neutral events to OpenAI Chat SSE;
  simulation routes/run are now awaitable so streamed providers integrate.
- Media limits and media bounding (`src/ai/media_limit.{hpp,cpp}`,
  `src/ai/model_request_media.{hpp,cpp}`, `tests/ai/media_limit_test.cpp`):
  count-limit parsing, hysteresis caps, inline byte budgets; five cases ported.
- Drive manifest (`src/simulation/manifest.{hpp,cpp}`,
  `tests/simulation/manifest_test.cpp`): validation, defaults, env/registry
  resolution; source and test rows DONE.
- Client service discovery (`src/client/service*.{hpp,cpp}`,
  `tests/client/service_test.cpp`): types, version matching, timing, decide,
  fallback, Basic auth header, decodeInfo, and probeResult; six rows DONE.
- SDK logging (`src/sdk/logging.{hpp,cpp}`, `tests/sdk/logging_test.cpp`):
  structured log conversion and level layer; source and test rows DONE.
- Simulation network (`src/simulation/backend/network.{hpp,cpp}`,
  `tests/simulation/network_test.cpp`): JSON routes, bounded request log,
  unmatched destination errors; source and test rows DONE.
- PTY tickets (`src/util/pty_ticket.{hpp,cpp}`,
  `tests/util/pty_ticket_test.cpp`): scoped one-time tickets with TTL; source and
  test rows DONE.
- Server session errors (`src/server/handlers/session_error.{hpp,cpp}`,
  `tests/server/session_error_test.cpp`): core error mapping and opaque
  failure helpers with log records; source and test rows DONE.
- Client usage (`src/util/client_usage.{hpp,cpp}`,
  `tests/util/client_usage_test.cpp`): last assistant token usage with boundary
  and compaction reset; source and test rows DONE.
- Config watch (`src/util/config_watch.{hpp,cpp}`,
  `tests/util/config_watch_test.cpp`): inputs predicate and plan targets; source
  and test rows DONE.
- Database batching (`src/util/database_batch.hpp`,
  `tests/util/database_batch_test.cpp`): parameter-limit batching helper; source
  row DONE (column count supplied explicitly instead of drizzle metadata).
- Keyed mutex (`src/util/keyed_mutex.{hpp,cpp}`, `tests/util/keyed_mutex_test.cpp`):
  per-key async mutex with cancellation-aware waiter removal; source and test
  rows DONE.
- FSUtil failure hooks (`src/util/fs_util.{hpp,cpp}`, `tests/util/fs_util_test.cpp`):
  injectable realPath/readFileString with PlatformError, EACCES/EPERM fallback and
  EIO fatal; upstream fs-util test row DONE.
- Code Mode fetch helper (`src/util/codemode_fetch.{hpp,cpp}`,
  `tests/util/codemode_fetch_test.cpp`): idempotency predicate and display;
  fetch test row DONE, source row TODO for full runtime.
- Command registry (`src/util/command.{hpp,cpp}`, `tests/util/command_test.cpp`):
  add/replace/get/list/execute, error mapping and parseArguments; source and
  test rows DONE.
- Session environment (`src/util/session_environment.{hpp,cpp}`,
  `tests/util/session_environment_test.cpp`): per-session replacement
  snapshots; source and test rows DONE.
- Code Mode handoff signal (`src/util/handoff_signal.{hpp,cpp}`,
  `tests/util/handoff_signal_test.cpp`): TTL/REFUSED and begin/clear/active;
  source and test rows DONE.
- X25519 (`src/util/x25519.{hpp,cpp}`, `tests/util/x25519_test.cpp`):
  RFC 7748 scalarMult/derivePublicKey/sharedSecret; Node and workerd rows
  plus test row DONE.
- Markdown frontmatter (`src/util/config_markdown.{hpp,cpp}`,
  `tests/util/config_markdown_test.cpp`): parse/parseOption/sanitize and
  joinLegacyVariant with YAML frontmatter subset; source and test rows DONE.
- PDF password detection (`src/util/pdf.{hpp,cpp}`, `tests/util/pdf_test.cpp`,
  `tests/fixtures/pdf/`): standard security handler owner/user checks for
  RC4, AES-128/256, R5/R6 hardening and public-key filter; source and test
  rows DONE.
- Session slug helper (`src/util/slug.{hpp,cpp}`, `tests/util/slug_test.cpp`):
  fixed adjective/noun lists and `create`; `util/slug.ts` source row DONE.
- Provider gateway test row (`tests/util/provider_gateway_test.cpp`):
  gatewayURL cases and `provider_gateway::fingerprint`; `gateway.ts` source
  stays TODO for chatAuth/catalogModel.
- Code Mode input blocks (`src/util/codemode_input_blocks.*`,
  `tests/util/codemode_input_blocks_test.cpp`): block extraction, duplicate/
  unclosed diagnostics, collision tracking and parse-error hints; source and
  test rows DONE.
- Inbox boundary plan and runner reach (`src/util/session_inbox_plan.*`,
  `src/util/session_runner_reach.*`, `tests/util/session_inbox_plan_test.cpp`):
  all 9 upstream plan cases plus the reach case; test row DONE, source rows
  stay TODO for the DB/service layer.
- Live session overlays (`src/util/live_text.*`, `src/util/live_tool_metadata.*`,
  `tests/util/live_{text,tool_metadata}_test.cpp`): ephemeral streamed text and
  running tool metadata overlay helpers; source and test rows DONE.
- `Model.parse` test row (`tests/schema/model_parse_test.cpp`): lenient
  `schema::model::parse` splits at the first slash; source `model.ts` stays
  TODO for its service layer.
- Session system prompt (`src/util/session_system_prompt.{hpp,cpp}`,
  `tests/util/session_system_prompt_test.cpp`): default prompt text inlined,
  `make`/`render` append shell/write/edit guidance and replace
  `${OPENCODE_TOOL_GUIDANCE}`. Source and test rows DONE.
- App metadata service (`src/util/app.{hpp,cpp}`, `tests/util/app_test.cpp`):
  `App.make`/`useragent`/`layer`/`configured`/`node`; source and test DONE.
- Core patch test suite (`tests/util/patch_upstream_test.cpp`): all 44 literal
  upstream cases plus the parameterized insertion-order case pass; fixed
  empty `*** Move to:` handling. `patch.test.ts` row DONE.
- Session usage and cost (`src/ai/session_usage.{hpp,cpp}`,
  `tests/ai/session_usage_test.cpp`): source and 3-case test row DONE.
- v1 provider option overlays (`src/util/config_provider_options.*`),
  shell/background result helpers, OAuth page, PTY protocol/config-model/
  logging test rows, MIME detection, core utilities (canonicalJSON, gatewayURL,
  lazy, token estimate, wildcard, error summary, git executable, private
  executable, which), server helpers/options/foundation, Azure Messages,
  OpenAI Chat/OpenAI-compatible/Cohere/xAI/OpenAI/Azure providers, embedding
  stack and Cohere provider all DONE.
- `provider/openai-chat.test.ts` (99 cases), `openai-compatible-chat.test.ts`
  (28) and `cohere.test.ts` (13) pass; sources for OpenAI-family providers
  remain partial until Responses/Images/Speech/Transcription/Decisions land.

## Earlier completed
- Media I/O, Anthropic compaction/thinking-binding, Groq, llm/raw-events/
  error-partial tests, schema 139/139, util, protocol 56/57, OpenAI Chat
  parser/body/stream, route client preparation, async tools, cache policy,
  effort updates, auth, executor, transport prep, generation, provider
  factory, API merging, model foundation, text runtime/loop/TestLLM, tool
  model/runtime, Cohere Chat, OpenAI freeform, Anthropic/Anthropic-compatible/
  DeepSeek/Cerebras/TogetherAI providers, server OpenAPI dump.

## Next steps
1. Small pure core units: `model.parse`, live-text/live-tool-metadata
   overlays, inbox plan/runner reach, database batch, slug, markdown config.
2. Full provider APIs: Responses, Images, Speech, Transcription, Decisions,
   `text.ts` compaction, image/media routes and providers.
3. Complete test rows blocked on those stacks; keep porting client/sdk/
   codemode/simulation units.
4. Replace `opencode_server --dump-openapi` with the real HTTP/SSE/WS runtime
   matching upstream OpenAPI and passing end-to-end SDK tests.

## Known gaps / blocked
- Missing JSON Schema derivation from C++ codecs blocks OpenAPI schema
  fidelity and `openapi-patterns.test.ts`; typed tool schemas need explicit
  JSON schemas (`DIVERGENCES.md`).
- `schema::LLMRequest` has no field-wise equality; tests use
  `tests/ai/request_eq.hpp`. `SessionEvent` Durable/All unions not ported.
- `opencode_server` has no HTTP/SSE/WS runtime yet (only OpenAPI dump).
- `tool_runtime` lacks interruption signal on `ExecuteContext`; Promise
  execution unsupported. fs-util injectable failure tests not ported.
- Google/Vertex embeddings, Cartesia/Deepgram/OpenAIDecisions media,
  compaction test rows, keyless auth and full provider APIs remain TODO.
