# State

Current milestone: M2 (AI runtime and provider slice).

Ledger: 2202 rows — 503 DONE, 1697 TODO, 2 EXCLUDED. `python3 tools/gate.py check`
passes; util/schema/ai/server suites pass.

## Just finished
- Command plugin helpers (`src/util/command_plugin.*`,
  `src/util/command_templates.hpp`, `tests/util/command_plugin_test.cpp`):
  literal template rendering, MCP prompt command naming, argument/error
  formatting and registry install for built-ins and MCP prompts; both upstream
  cases pass; test row DONE, source row TODO for plugin runtime registration.
- Verbosity plugin helpers (`src/ai/verbosity.*`, `tests/ai/verbosity_test.cpp`):
  model ID support rules, provider-package mapping and textVerbosity hook
  applied over resolved model info; upstream case passes; test row DONE,
  source row TODO for plugin hook registration.
- Claude Agent pending tools and hooks (`src/ai/claude_agent/tools/pending.*`,
  `hooks.*`, `tests/ai/claude_agent_pending_hooks_test.cpp`): awaitable
  call manager with PreToolUse IDs, PostToolUse replacements and clear
  cancellation; both source rows DONE with focused tests.
- MCP Code Mode defaults (`src/util/mcp_codemode_defaults.*`,
  `tests/util/mcp_codemode_defaults_test.cpp`): pure server transform turning
  off Code Mode for executor.sh/executor mcp and adding PostHog tools-mode
  header unless codemode/mode is configured; all 15 upstream cases pass; test
  row DONE, source row TODO for plugin hook registration.
- Flag resolve (`src/schema/config/flag_resolve.*`,
  `tests/schema/flag_resolve_test.cpp`): pure `Flag.resolve` ported with
  OPENCODE_FLAGS parsing/wildcards, experimental document precedence, global
  `all_flags`, opt-in-only and local-only rules; all 10 pure upstream cases
  pass; resolve.ts row DONE, flag.test.ts stays TODO for Effect service cases.
- Claude Agent tool bridge (`src/ai/claude_agent/tools/names.*`, `result.*`,
  `tests/ai/claude_agent_tools_test.cpp`): name shortening/sanitizing with
  lookup, tool result conversion to MCP + hook replacement, and tool-group
  collection with media/abort/error flags; all 3 literal upstream cases pass;
  names.ts, result.ts and tools.test.ts rows DONE.
- LayerNode compile-child test (`tests/util/layer_node_child_test.cpp`): all 6
  upstream cases for tagged reachability, host globals/fresh locals, missing
  host errors, global replacement rejection and host replacements; test row DONE.
- Observability test (`tests/util/observability_test.cpp`): all 6 core cases
  for OTEL resource decoding/conflicts, invalid-endpoint local fallback,
  concurrent file logger atomic lines and nested flatten; `optionsFromEnv()`
  and env-default one-arg `makeLayer` added; test row DONE.
- Client worktree test (`tests/client/worktree_test.cpp`): all 6 upstream
  cases for `Worktree.adopt` (superseded, previous/global, unrelated/workspace,
  Windows, aliases/escape) and durable `Resolved` decode without `adopted`;
  client test row DONE, linked with `lazycode_schema`.
- Claude Agent helpers (`src/ai/claude_agent/{record,checkpoints,system_prompt,
  usage}.{hpp,cpp}`, `request_kind.hpp`,
  `tests/ai/claude_agent_helpers_test.cpp`): record storage round-trip and
  removal, checkpoint IDs, system prompt presets, usage snapshots; 5 source
  rows DONE with focused tests.
- Claude Agent history sync (`src/ai/claude_agent/{prompt,fingerprint,decide,
  convert_to_claude_message,catch_up}.{hpp,cpp}`, `record.hpp`,
  `tests/ai/claude_agent_sync_test.cpp`): canonical message groups,
  fresh/changed/catch-up/continue decisions, safe tool-call boundaries, and
  catch-up content conversion; all 7 upstream sync cases ported and DONE.
- Model retry and session retry (`src/ai/model_retry.{hpp,cpp}`,
  `src/ai/session_runner_retry.{hpp,cpp}`,
  `tests/ai/session_runner_retry_test.cpp`): backoff policy, unreachable
  budget, certificate/timeout rules, hook decision normalization, one-shot
  retries; 8 upstream cases ported (toSessionError cases remain TODO).
- Subagent completion (`src/ai/subagent_completion.{hpp,cpp}`,
  `tests/ai/subagent_completion_test.cpp`): report text joins, clean/truncate,
  background item formatting, join-mode hiding, cancelled replay, synthetic
  delivery with notification ack; all 6 upstream cases ported and DONE.
- Context usage classifier (`src/ai/context_usage_classify.{hpp,cpp}`,
  `tests/ai/context_usage_classify_test.cpp`): token estimates, prompt density,
  global agents paths, source buckets, tool/synthetic classification, system
  update routing; 6 focused cases (DB runtime tests remain TODO).
- Tool model policy (`src/ai/tool_model_policy.{hpp,cpp}`,
  `tests/ai/tool_model_policy_test.cpp`): full `modelTools` selection with
  GPT-5 patch rules, Code Mode hiding and websearch; five pure cases ported
  with literal names (runtime integration cases remain).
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
