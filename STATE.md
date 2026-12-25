# State
Current milestone: M2 (AI runtime and provider slice).
Ledger: 2202 rows — 586 DONE, 1614 TODO, 2 EXCLUDED. `python3 tools/gate.py check` passes; util/schema/ai/server/client suites pass; full schema_tests 2826 assertions in 322 cases; full ai_tests 7784 assertions in 1001 cases.
- Machine join and identity (`src/schema/machine_join.{hpp,cpp}`, `src/schema/machine_identity.{hpp,cpp}`, strict base64url in `src/util/base64.*`, `tests/schema/machine_join_test.cpp`): ordered ocjoin_ wire encode/decode with 4096 cap and reach filtering; Ed25519 fromSeed/verify over OpenSSL, InvalidKey codec, node home-key creation/mode checks/retry, KV seed service; all 15 literal machine-join.test.ts cases pass; both source and test rows DONE.
- Code Mode snapshots (`src/schema/codemode_snapshots.{hpp,cpp}`, `src/schema/codemode_snapshot_file.{hpp,cpp}`, `src/platform/file_ops.{hpp,cpp}`, `tests/schema/codemode_snapshot_test.cpp`): Header/Defect/TooLargeError/WriteError codecs, in-memory store, file store with magic/version/length header, atomic private writes, damaged-file discard, safe run IDs and retention/grace sweep; all 20 literal snapshot-file cases plus codec case pass; two source and one test rows DONE.
- MCP target parsing (`src/schema/mcp_target.{hpp,cpp}`, `src/util/url.{hpp,cpp}`, `tests/schema/mcp_target_test.cpp`): local/remote target parsing and OAuth URL validation, withProtocol, dialUrl boundary table (Google/Zoho/Dropbox/Wolfram/LaunchDarkly/loopback), withoutDialParams; JS-like URL hostname/origin/pathname/searchParams; 4 focused cases (69 assertions); source row DONE.
- Core tagged errors (`src/schema/{filesystem_error,mcp_errors,session_errors}.{hpp,cpp}`, `tests/schema/core_errors_test.cpp`): FileSystem.UnavailableError, MCP auth/config/connect/lifecycle/skill errors, all 17 Session errors with ID validation, structured step error and computed messages; 6 focused cases (74 assertions); three source rows DONE.
- Session stored schemas and recent text (`src/schema/session_stored.{hpp,cpp}`, `src/schema/session_recent_text.{hpp,cpp}`, `tests/schema/session_recent_text_test.cpp`): media ref helpers, FileRef/File union, ToolFileRef, stored UserPayload/User codecs, kept/messageToText for Info and stored User, UTF-16 code-point tool output truncation, tool content serialization; 11 focused cases (84 assertions); both source rows DONE.
- Vertex text embeddings `:predict` protocol (`src/ai/protocols/google_vertex_predict_embeddings.{hpp,cpp}`, `tests/ai/google_embedding_test.cpp`): text-only Unsupported rejection, per-instance taskType/title and inputType mapping, dimensions/parameters native override, host body deep merge, prediction statistics/metadata into usage/native, endpoint paths, maxValues=250; 5 focused cases; source row DONE.
- Z.AI/Alibaba Messages and Chat dialects (`src/ai/protocols/{zai,alibaba}_{messages,chat}.{hpp,cpp}`, `tests/ai/zai_alibaba_test.cpp`, callable `utils::cache::cacheControl`): typed option validation, base-field erasure, thinking budgets/precedence, GLM tool-stream detection, compatibility/capabilities/API metadata, cache/audio lowering and unknown-native merging; 10 focused cases (203 assertions); four source rows DONE.
- Google/Vertex embedding protocols (`src/ai/protocols/google_embed_content.*`, `src/ai/protocols/google_vertex_embed_content.*`, `tests/ai/google_embedding_test.cpp`): batchEmbedContents and embedContent bodies, config/native merging, usage/native metadata, error mapping and maxValues; 7 focused cases (39 assertions); both source rows DONE.
- Gateway protocol wrapper (`src/ai/protocols/utils/gateway_protocol.hpp`, `tests/ai/gateway_protocol_test.cpp`, generalized `src/ai/route/protocol.hpp` extend): prepare/body shallow merge, metadata extraction from frame/response/choices with deep merge, finish-only native attachment, onHalt/event/terminal forwarding; 5 focused cases (47 assertions); source row DONE.
- Bedrock media lowering (`src/ai/protocols/utils/bedrock_media.{hpp,cpp}`, `tests/ai/bedrock_media_test.cpp`): MIME routing to image/audio/video/document JSON blocks, inline base64 canonicalization, S3 audio/video sources, document label sanitization/truncation/uniqueness/rename notice; 4 focused cases (174 assertions); source row DONE.
- Gemini generate/embed content utils (`src/ai/protocols/utils/gemini_generate_content.{hpp,cpp}`, `src/ai/protocols/utils/gemini_embed_content.{hpp,cpp}`, `tests/ai/gemini_content_test.cpp`): lenient modality counts, usage/native metadata, chunk decode/track, blocked/content-filter/incomplete errors, path/framing, tool media/media parts, embed content/config/usage and codecs; 11 focused cases (276 assertions); both source rows DONE.
- Protocol media input (`src/ai/protocols/utils/media_input.{hpp,cpp}`, `tests/ai/media_input_test.cpp`): inline byte decoding/rejection, query validation/stringification, provider ref matching, decoded/image output assets, multipart FormData fields with overlay/reserved merging and repeated scalar arrays; 7 focused cases (111 assertions); source row DONE, upstream test row still TODO for image-edit/decision plain input (`ai.image.request`/`ai.decision.request`).
- Model setting inheritance (`src/ai/model_inherit.{hpp,cpp}`, `src/ai/provider_package_metadata.{hpp,cpp}`, focused tests): transcription wire-protocol map, Bedrock alias detection with package metadata, AWS settings omission (Alibaba keeps region), custom/unknown and Bedrock targets pass through; generated provider package metadata + aliases/auth helpers ported; 4 focused cases (66 assertions); `model/inherit.ts` DONE, loader rows TODO.
- FSUtil core filesystem suite (`tests/util/core_filesystem_test.cpp`): all 26 literal upstream cases ported over `src/util/fs_util.*`; added injectable `Hooks::exists` and `Service::up` for the first-match spy case; test row DONE, `filesystem.ts` service row TODO.
- MCP instructions (`src/schema/mcp_instructions.{hpp,cpp}`, focused tests): reachable-server filtering via direct/Code Mode catalog paths, entries/render and list-update deltas, removed guidance; all 5 literal upstream cases pass; source and test rows DONE.
- Skill instructions (`src/schema/skill_instructions.{hpp,cpp}`, `src/schema/skill.cpp`, focused tests): available-skill policy filtering, entries/render and list-update deltas, removed guidance; all 7 literal upstream cases pass; source and test rows DONE.
- AI SDK native rewrite (`src/ai/aisdk_native.{hpp,cpp}`, focused tests): package/host routing, settings/headers/body overlays, Bedrock and OpenRouter translation, sdkSettings/nativeOptions; all 21 literal upstream cases plus 3 focused cases; source and test rows DONE.
- Schema re-export shims (`session/schema.ts`, `session/message.ts`, `session/event.ts`, `plugin/rpc.ts`): mapped to existing C++ `schema::session`, `schema::session_message`, `schema::session_event` and `schema::rpc` headers/codecs; four source rows DONE.
- Claude context caps (`src/ai/provider_claude_context_caps.{hpp,cpp}`, focused tests): effective input window min/fallback, claude-family cap to 432k preserving input/output, non-Claude and absent models untouched; 3 focused cases (32 assertions); source row DONE.
- Plugin source directory (`src/util/plugin_source_directory.{hpp,cpp}`, focused tests): `plugin`/`plugins` discovery, source-file/directory filtering, symlink resolution, sorted targets, failed-read fallback; `fs_util::Service` gained injectable directory-entry/isFile hooks; 5 focused cases (11 assertions); source row DONE.
- Session settlement, identity and fork-notice helpers (`src/schema/interaction_settlement.{hpp,cpp}`, `src/schema/plugin_identity.{hpp,cpp}`, `src/schema/plugin_fork_notice.{hpp,cpp}`, focused tests): ordered form cancel/permission reject settlement with ignored item errors and propagated lookups, exact model identity block, exact fork notice + synthetic payload; 10 focused cases (33 assertions); three source rows DONE.
- LiteLLM OAuth, prompt-cache-key and thinking-signature helpers (`src/schema/oauth_litellm.{hpp,cpp}`, `src/ai/provider_prompt_cache_key.{hpp,cpp}`, `src/ai/thinking_signature.{hpp,cpp}`, focused tests): strict sign-in metadata decode and proxy token acceptance, 12-provider cache-key transform, per-route signature memory; 14 focused cases (120 assertions) including 2 literal LiteLLM cases; three source rows DONE.
- Push crypto and DPoP (`src/util/push_crypto.{hpp,cpp}`, `src/util/oauth_dpop.{hpp,cpp}`, focused tests): exact Android known-key box/sealed secret, P-256 agreement/HKDF/AES-GCM seal, random keys/nonces, JWK key generation and ES256 proof with URL normalization/key checks; 8 focused cases (235 assertions); both source rows DONE.
- Worktree directory, protected paths, file retention and bounded HTTP bodies (`src/schema/worktree_directory.{hpp,cpp}`, `src/util/filesystem_protected.{hpp,cpp}`, `src/util/file_retention.{hpp,cpp}`, `src/util/http_body.{hpp,cpp}`, focused tests): canonical directory resolution with error, home/protected names, mtime retention cleanup, bounded response collection; 12 focused cases; four source rows DONE.
- Session helpers and Neon plugin (`src/schema/session_affinity.hpp`, `src/schema/automation_author.hpp`, `src/schema/subagent_depth.{hpp,cpp}`, `src/ai/provider_neon.{hpp,cpp}`, focused tests): affinity lookup, author matching, subagent depth walk, Neon env method transform; 6 focused cases; four source rows DONE.
- Permission and managed policy (`src/schema/permission_policy.{hpp,cpp}`, `src/schema/managed_policy.{hpp,cpp}`, `tests/schema/permission_policy_test.cpp`): path/machine/workspace case rules, explicit actions, layered rule evaluation, reachable effects, config statement precedence/messages, tool/auto/opaque and save decisions, integration resources/accounts; 13 focused cases; both source rows DONE, `config/policy.test.ts` TODO for plugin runtime.
- Instructions engine (`src/schema/instructions.{hpp,cpp}`, `tests/schema/instructions_test.cpp`): typed sources, combine/read/diff, rendering, SHA-256 hashing and list diff/update; all 14 upstream cases pass; rows DONE.
- Repository parsing (`src/util/repository.{hpp,cpp}`, `tests/util/repository_test.cpp`): GitHub/host/scp/URL/file references, validation, cache paths; all 7 upstream cases pass; rows DONE.
- Reference guidance (`src/schema/reference_instructions.{hpp,cpp}`, `tests/schema/reference_instructions_test.cpp`, `tests/support/instructions_harness.hpp`):
  injected reference list, description filter/name sort, entries and list updates; all 4 upstream cases (8 assertions) pass; rows DONE.
- Agent instructions (`src/schema/agent_instructions.{hpp,cpp}`, `tests/schema/agent_instructions_test.cpp`):
  exact starting/changed/switched/withdrawn texts, structured selected/unselected handling and silent same-agent removal; 4 focused cases (24 assertions) pass; source row DONE.
- Builtin instructions (`src/schema/builtins_instructions.{hpp,cpp}`, `tests/schema/builtins_instructions_test.cpp`):
  host-local date strings, location/machine environment blocks and temp-dir removal/restoration; all 4 upstream cases plus 3 focused cases pass; rows DONE.
- Attribution provider plugins (`src/ai/provider_attribution.*`, `tests/ai/provider_attribution_test.cpp`): five rule-based header transforms, matching/stamping and partial plugin-ID registration; 18 focused cases pass; source plus five test rows DONE; full ProviderPlugins registry not ported.
- Databricks provider plugin transforms (`src/ai/provider_databricks.*`, `tests/ai/provider_databricks_test.cpp`): integration env method, DATABRICKS_HOST normalization/template substitution and Claude model cacheFormat compatibility; both literal upstream cases pass and both rows DONE; plugin host registration/runtime remains unported.
- Claude Agent accounts (`src/ai/claude_agent/claude/accounts.*`, `tests/ai/claude_agent_accounts_test.cpp`): watch buffering/visibility and error tracking, account selection/rotation, side-call and fork precedence, credential bypass and persistence; 10 focused cases pass; source row DONE, FakeClaude session integration TODO.
- Claude Agent fork (`src/ai/claude_agent/claude/fork.*`, `tests/ai/claude_agent_fork_test.cpp`): injected SDK callbacks verify the requested boundary and copied prefix, map fresh UUIDs and delete a rejected fork; 4 focused cases pass; source row DONE.
- Config variable substitution (`src/util/config_variable.*`,
  `tests/util/config_variable_test.cpp`): `{env:}` JSONC-aware escaping,
  `{file:}` relative/home paths, comment skip, references, warnings and
  injectable reader; literal upstream case plus 5 focused cases pass; source
  row DONE, config.test.ts TODO for Config service.
- Claude Code query options helpers (`src/ai/claude_agent/claude/query_options.*`,
  `tests/ai/claude_agent_query_options_test.cpp`): isolation env,
  connection env, configDir ~ expansion/resolution, default-folder dropping;
  literal upstream accounts case and 3 focused cases pass; base/session TODO.
- Claude Code probe helpers (`src/ai/claude_agent/claude/probe.*`,
  `tests/ai/claude_agent_probe_test.cpp`): version compatibility gating,
  context discovery support, context-window validation, login detection and
  login messages; both literal upstream pure cases and focused edge tests pass;
  run/discoverContext still TODO.
## Just finished
- Claude Agent stream conversion (`src/ai/claude_agent/stream.{hpp,cpp}`,
  `tests/ai/claude_agent_stream_test.cpp`, recording fixtures): metadata,
  text/reasoning blocks, tool calls, usage/finish metadata, typed quota
  errors; all 5 literal upstream error.test.ts cases pass; convert-claude-stream
  source and error.test rows DONE.
- Claude Agent terminal errors (`src/ai/claude_agent/error.{hpp,cpp}`,
  `tests/ai/claude_agent_error_test.cpp`): rate-limit/assistant
  diagnostics, login hint rewrite, 5xx retry messages, quota window body,
  reset text, wait; injectable clock/formatter; error.ts source row DONE,
  error.test.ts TODO for convert stream + toSessionError.
- JSON request compression (`src/ai/route/send.{hpp,cpp}`,
  `src/ai/route/media.cpp`, `tests/ai/request_encoding_test.cpp`): gzip
  (level 1 above 2 MiB else default) and zstd bodies with `content-encoding`,
  plain-JSON fallback, encoding wired through embedding/media route; linked
  zlib/zstd; all 3 literal upstream request-encoding cases pass; send.ts source
  and test rows DONE.
- Verbosity plugin helpers (`src/ai/verbosity.*`, `tests/ai/verbosity_test.cpp`): model support rules, package mapping, textVerbosity hook; upstream case passes; test row DONE, source TODO for plugin hook registration.
- Claude Agent pending tools and hooks (`src/ai/claude_agent/tools/pending.*`, `hooks.*`, `tests/ai/claude_agent_pending_hooks_test.cpp`): awaitable call manager, Pre/Post hooks, cancellation; source rows DONE with focused tests.
- MCP Code Mode defaults (`src/util/mcp_codemode_defaults.*`, `tests/util/mcp_codemode_defaults_test.cpp`): executor rules and PostHog header; 15 upstream cases pass; test row DONE, source TODO for plugin hook registration.
- Flag resolve (`src/schema/config/flag_resolve.*`, `tests/schema/flag_resolve_test.cpp`): pure Flag.resolve with flags parsing, wildcards, precedence; 10 pure upstream cases pass; resolve.ts DONE, flag.test.ts TODO.
- Claude Agent helpers (`src/ai/claude_agent/{record,checkpoints,system_prompt,usage}.{hpp,cpp}`, `tests/ai/claude_agent_helpers_test.cpp`): storage round-trip, checkpoint IDs, prompts, usage; 5 source rows DONE.
- Claude Agent history sync (`src/ai/claude_agent/{prompt,fingerprint,decide,convert_to_claude_message,catch_up}.{hpp,cpp}`, `tests/ai/claude_agent_sync_test.cpp`): groups, decisions, safe boundaries; all 7 upstream sync cases DONE.
- Model retry and session retry (`src/ai/model_retry.*`, `src/ai/session_runner_retry.*`, `tests/ai/session_runner_retry_test.cpp`): backoff, unreachable budget, certificate/timeout rules, hook decisions; 8 cases ported (toSessionError cases TODO).
- Subagent completion (`src/ai/subagent_completion.*`, `tests/ai/subagent_completion_test.cpp`): report formatting, clean/truncate, background items, join-mode; all 6 upstream cases DONE.
- Context usage classifier (`src/ai/context_usage_classify.*`, `tests/ai/context_usage_classify_test.cpp`): token estimates, buckets, tool/synthetic/system routing; 6 focused cases (DB runtime tests TODO).
- Tool model policy (`src/ai/tool_model_policy.*`, `tests/ai/tool_model_policy_test.cpp`): GPT-5 patch rules, Code Mode hiding, websearch; five pure cases ported.
- Simulation protocol suite (`tests/protocol/simulation_protocol_test.cpp`): all 17 cases for JSON-RPC, notifications, handshake, surfaces, tools; fixed response oneOf + capability order.
- Simulation OpenAI route (`src/simulation/backend/openai.*`, `tests/simulation/openai_test.cpp`): provider-neutral events to OpenAI Chat SSE; awaitable routes/run.
- Media limits and bounding (`src/ai/media_limit.*`, `src/ai/model_request_media.*`, `tests/ai/media_limit_test.cpp`): count limits, hysteresis caps, inline budgets; five cases ported.
- Drive manifest (`src/simulation/manifest.*`, `tests/simulation/manifest_test.cpp`): validation, defaults, env/registry; source and test rows DONE.
- Client service discovery (`src/client/service*.{hpp,cpp}`, `tests/client/service_test.cpp`): versions, timing, decide, fallback, auth, probe; six rows DONE.
- Simulation network (`src/simulation/backend/network.*`, `tests/simulation/network_test.cpp`): JSON routes, bounded log, unmatched errors; source and test rows DONE.
- Earlier completed utilities/tests remain valid: canonicalJson, gatewayURL, lazy, token estimate, wildcard, error_summary, git executable, which, MIME, PTY protocol, OAuth page, shell/background result, config provider options, session usage, patch (44 cases), app, session system prompt, model parse, live text/tool metadata, session inbox plan/runner reach, codemode input blocks, provider gateway fingerprint, slug, PDF password (6), config markdown (13), x25519 (7), handoff signal, session environment, command registry, codemode fetch, fs_util, keyed mutex (3), database batch, config watch, client usage, logging/otlp/observability, layer node, worktree adopt.
## Active
- None; next candidate: standalone core helpers (skill-scan, integration/connection, config host) and AI protocol utilities.
## Blocked
- Full completion cannot fit one context: 1614 TODO rows remain across core/server/plugin/client/sdk/codemode/simulation/AI.
- Claude Agent runtime/integration blocked on ClaudeSession/ClaudeStatus/ClaudeAccounts, FakeClaude/FakeIO, recordings, convert-claude-stream, toSessionError/error classes.
- OpenAI/xAI/Azure full behavior blocked on unported Responses/Images/Speech/Transcription/Decisions protocols and options.
- No image/speech/transcription/decision/media-model/media-client stack; `api-media`, `media-outcomes`, provider image tests blocked.
- Compaction, keyless-auth (Azure/Vertex/Bedrock), automatic JSON Schema derivation, state.ts, Database/SQLite, Bus/plugin/session runtime, server runtime (fetch/handlers/routes/event-feed) unported.
- `send.ts` lacks upstream `fetch` override (port uses one HTTP client and explicit middleware); documented in DIVERGENCES.
