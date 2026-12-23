# State

Current milestone: M2 (first provider slice: ai core, OpenAI Chat, Anthropic Messages, cassette replayer). M1 is complete: schema 139/139, util 75/75.

Just finished (M2 foundations in `port/src/ai`, tests in `port/tests/ai`):
- The AI schema data model: ids, finish/partial details, options, messages,
  tools, events (Usage, StreamEvent, ResponseFold), errors (the reason union
  and its codecs), media assets with their JSON codec, and the schema barrel.
- Provider helpers: partial-JSON parsing, magic-byte media type detection,
  shared token math/media references/error constructors/billing readers.
- Route foundations: endpoint URL construction (URL parsing, query editing,
  deferred base URLs) and the auth chain (redacted secrets, headers, auth
  sources, credential/definition composition, request key resolution).

Next step:
- M2 continues with `src/api.ts` and `src/provider.ts` (the API/model records
  over these pieces), `src/route/protocol.ts`, then the route executor and the
  first protocols. `route/framing.ts` needs the port's async `Stream`
  abstraction, which is not designed yet: decide it (bounded channel or
  pull-based async generator over asio) before porting framing and the HTTP
  route client. Then port OpenAI Chat and Anthropic Messages, and add
  `bin/cassette_replay` (study `upstream/packages/ai-rs/` for replay matching).

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace.
- Do not run two agent sessions in one workspace: they share build-gate/,
  ledger.tsv and CMakeLists.
- SessionEvent Durable/All payload unions are not ported as types yet; the
  manifest unit should build them from Definitions()/DurableDefinitions().
- Branded upstream strings are std::string aliases; validation lives in
  codecs/functions instead of distinct types (see ARCHITECTURE.md).
- Automation.durationMillis parses Effect-style duration strings locally; move
  it to a shared util when config/warming needs the same parser.
- The layer-node port resolves and validates graphs like upstream, but Effect
  scopes/memo maps are RAII + memo maps; core's ported layer-node tests
  (M6) may need the memo semantics tightened.
- AI ledger rows stay TODO until their upstream test files are ported even
  where the source is done; `packages/ai/test/schema.test.ts` alone covers
  the schema rows, framing and tool-result helpers.
