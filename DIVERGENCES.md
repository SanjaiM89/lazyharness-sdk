# Divergences

Behaviour where the C++ port deliberately differs from upstream, or where an
Effect/runtime concept was mapped onto a C++ one. One entry per substitution.

## Process spawner (`packages/util/src/cross-spawn-spawner.ts`)

- `unref()` removes the child from the process-group registry but the exit
  reaper stays armed, so the executor keeps running until the child is reaped.
  Node's unref lets the event loop exit while the child keeps running; the C++
  port prefers deterministic reaping over exiting with a zombie.
- `SIGPIPE` is ignored process-wide once a spawner is constructed (as libuv
  does) and restored to the default in the child before `exec`.
- Executable lookup uses glibc `execvpe`, which searches `PATH` from the
  caller's environment even when `CommandOptions::env` replaces it.
  cross-spawn resolves the executable against the provided environment.
- Windows-specific spawner behaviour (cmd.exe quoting, `taskkill`, overlapped
  pipes) is not ported; this is a Linux implementation.

## npm (`packages/util/src/npm.ts`)

- Installs shell out to the npm CLI instead of driving `@npmcli/arborist`
  in-process. Behaviour visible to callers is the same, but a cold dist-tag
  install fetches the registry packument twice (abbreviated manifest, then
  full document) where arborist with `fullMetadata: true` fetches it once;
  `packages/core/test/npm.test.ts`'s "fetches the packument once" case
  therefore asserts at most two fetches.
- npm specs are parsed by a local subset of `npm-package-arg`; Git ref
  resolution uses `git ls-remote` rather than pacote's cached fetchers.
- The npm CLI cannot install a `::path:` monorepo subdirectory, so the port
  clones the repository at the ref itself, installs the subdirectory as a
  local package, records the resolved commit in the lockfile, and keeps the
  clone under the generation's `.sources` directory. It clones every Git spec
  this way, rewrites relative `file:` dependencies in the clone to absolute
  paths, and passes `--install-links` so the installed files are copies rather
  than symlinks. This also avoids npm 9 failing with `ENOENT` on relative
  `file:` dependencies inside Git packages; the lockfile's `resolved` entry is
  rewritten back to the Git URL and commit so revision reads match upstream.

## Runtime imports (`packages/util/src/runtime/import.*.ts`)

- Dynamic JS module loading maps to `dlopen`/`dlsym` of shared objects;
  `resolveModule` searches the caller directory and its parents for `name`
  and `libname` with a shared-object extension instead of Node's package
  resolution. Both the Bun and Node upstream implementations use this one
  platform-neutral loader.

## Layer graphs (`packages/util/src/effect/layer-node.ts`, `app-node.ts`, `app-node-platform.ts`)

- The Effect Layer graph compiler is ported as `util::layer_node`: services
  live in a `Context` keyed by `std::type_index`, a `Layer` is a build function
  with a shared identity token (so deduplication matches upstream's Layer
  object identity), and graph errors are exceptions instead of an Effect error
  channel. Effect scopes and memo maps become RAII contexts with per-build and
  shared memo maps; the resolution rules (tags, replacements, cycle detection,
  host borrowing, shared domains, duplicate-implementation checks) follow
  upstream.
- `app-node.ts` tags are plain values. `app-node-platform.ts` maps
  `filesystem` and `path` to function tables over `fs_util`/`std::filesystem`
  instead of `@effect/platform-node` services; `fetch`/`httpClient` become the
  port's `Fetch` function and its `HttpClient` wrapper, with the embedder
  supplying the actual transport (there is no implicit global fetch).

## Tool contract (`packages/schema/src/tool.ts`)

- The runtime execution contract is split into `schema/tool_runtime.hpp`
  because `tool.hpp` is included by `agent.hpp`/`session_message.hpp` and must
  stay cycle-free; both files are listed for the one upstream row.
- `Context.cancel` is a `std::stop_token` instead of an `Effect<void>`: C++
  tools poll or await the token rather than awaiting an effect.
- `ValueSchema` is a type-erased decode/encode pair over JSON instead of a
  union of Effect Schema, Standard Schema and JSON Schema values.
- Code Mode markers that upstream attaches as symbol properties on the
  execute function are carried in an `ExecuteHandle` beside it.

## Process API (`packages/util/src/process.ts`)

- `runStream` delivers lines through a `LineHandler` callback instead of a
  lazy Effect `Stream`; the handler runs before the next chunk is read, which
  gives the same backpressure but no pull-based laziness.
- `RunOptions::stdinStream` is a pull function returning chunks instead of an
  Effect `Stream<Uint8Array>`.
- Abort signals use `std::stop_token` instead of `AbortSignal`.

## Media asset (`packages/ai/src/media.ts`, `media-state.ts`)

- `Asset.Input.middleware` is omitted: the runtime-only HTTP middleware for
  `url` downloads arrives with the request executor instead of the asset.
  `headers` are kept in `media_state::AssetState`, which the asset owns through
  a shared `Handle` rather than upstream's `WeakMap` keyed by object identity.
- `Media.Input` has no `URL` variant (`Asset | std::vector<uint8_t> |
  std::string`); an `ArrayBuffer` input is a `std::vector<uint8_t>`. A URL
  object therefore arrives as its string, so only http(s) strings become `url`
  sources; other schemes (`gs://`) are treated like upstream treats a plain
  string.
- `Asset.inline()` is `inline_()` because `inline` is a C++ keyword.
- `AssetEncoded` is not a separate type: `Codec<Asset>` is the encoded form and
  `Asset::toJSON()` matches it.
- `MediaIO` functions take the request executor (`route::executor::Execute`)
  explicitly instead of reading `RequestExecutor.Http` from Effect context.
  URL downloads follow redirects by hand and drop download headers on
  cross-origin hops; per-asset middleware remains omitted.

## Protocol API surface (`packages/protocol/src/`)

- Route definitions are plain `Route`/`Group` tables in `src/protocol/` instead
  of Effect `HttpApi` values: the C++ port has no type-level middleware or
  schema reflection. Middleware (authorization, location resolution) and the
  error responses it injects are not modeled yet; they arrive with the server
  port.
- The OpenAPI document names request/response schemas by identifier
  (`$ref: #/components/schemas/<Identifier>`) instead of deriving JSON Schema
  from the codecs, because C++ codecs have no schema reflection. The operation
  surface (method, path, operation id) is complete.

## Async streams (`effect/Stream` -> `src/util/stream.hpp`)

- Effect streams are chunked; the C++ `Stream` emits one item per pull and
  carries failures in `Result`. Pulling is the backpressure, and `decodeText`
  emits one string per input chunk (possibly empty), like `TextDecoder`.
- `lines` framing tests blankness with ASCII whitespace only, while
  JavaScript's `String.trim` also drops Unicode space characters.

## Stream events (`packages/ai/src/schema/events.ts`)

- `ToolInputDelta.input` is decoded data, not the lazy getter upstream uses to
  parse the accumulated text on each read. The fold never touches it either
  way, but `response.test.ts`'s "completes a step without reading the partial
  input of its tool-input deltas" cannot count reads; it checks instead that
  folding a delta adds no content and leaves the delta event unchanged.

## JSON object key order (`nlohmann::json`)

- Upstream builds plain JavaScript objects, whose key order follows insertion.
  The port's `Json` is backed by `std::map`, so keys come out sorted. Provider
  bodies and generated text (for example `openai-freeform.ts` option lines,
  grammars, and `session-recent-text.ts` tool-call inputs) therefore list
  object keys in sorted order instead of the upstream insertion order.
  Semantics are unchanged; exact-string comparisons against upstream order are
  adapted in the tests.

## Surrogate sanitizing (`packages/ai/src/utils/sanitize.ts`)

- `sanitizeSurrogates` is overloaded for a `std::string` and for a JSON tree
  instead of taking a generic JS value. Media assets, secrets and durations are
  not part of the JSON tree, so their codecs leave them untouched; unchanged
  JSON subtrees compare equal but are not reference-shared because `Json` is a
  value type.

## X25519 (`packages/core/src/machine/x25519*.ts`)

- The Node `node:crypto` and workerd plain-JS implementations collapse into
  one pure C++ `scalarMult`; wrong-length inputs throw `std::range_error`
  (JavaScript's `RangeError`) and `sharedSecret` returns `std::nullopt` for
  wrong lengths.

## Simulation network and OpenAI backend

- Simulation routes return an awaitable MatchResult and Run::execute is a coroutine so the OpenAI backend can drain provider streams. Provider disconnects surface as network TransportError with the disconnect message.
- The OpenAI simulation route accepts a Provider callback returning util::Stream of provider-neutral events; the full SimulatedProvider control service remains unported.

## Claude Agent stream conversion (`packages/core/src/plugin/provider/claude-agent/language-model/convert-claude-stream.ts`)

- Stream parts are a local `stream::Part` variant (`response-metadata`,
  text/reasoning start/delta/end, `tool-call`, `finish`, `error`) with a
  `stream::type` discriminator instead of `@ai-sdk/provider`'s
  `LanguageModelV3StreamPart`. Limited failures carry `schema::AIError` with
  `QuotaExceeded` (body and `retryAfterMs` included); other failures carry
  `claude_agent::error::Failure`. Provider metadata uses
  `{"claude-agent": {...}}` like upstream. Reset text formatting and the clock
  are injectable via `error::Options`; defaults use local time and
  `system_clock`.

## Claude Code query options (`packages/core/src/plugin/provider/claude-agent/claude/query-options.ts`)

- Connection headers are held in a `std::map`, so `ANTHROPIC_CUSTOM_HEADERS`
  lists names in sorted order instead of JavaScript insertion order. Header
  semantics are unchanged.

## Config variable substitution (`packages/core/src/config/variable.ts`)

- JSON/JSONC validation uses a small local parser (comments, trailing commas,
  strict JSON string escapes) rather than `jsonc-parser`. Missing-file warnings
  are delivered through the `Options::warn` callback instead of Effect logging,
  and input/output are synchronous strings. File reader, process environment
  and home directory are injectable for tests.

## Claude Agent fork (`packages/core/src/plugin/provider/claude-agent/claude/fork.ts`)

- The Claude Agent SDK session functions (`getSessionMessages`,
  `forkSession`, `deleteSession`) are injected as `asio::awaitable` callbacks
  in `claude::fork::Sdk` rather than loaded dynamically. Message `message`
  bodies compare by `schema::Json` value equality instead of JavaScript's
  insertion-order `JSON.stringify`; verification errors propagate as
  `std::runtime_error` after awaiting fork cleanup.

## Claude Agent accounts (`packages/core/src/plugin/provider/claude-agent/claude/accounts.ts`)

- `accounts::Request` carries the fields account rotation uses (`sessionID`,
  `sourceID`, `connection`, `emit`); the full `ClaudeSessions` request and
  runtime are not yet ported. Session execution, key/value storage, error
  driver options and the retry log callback are injected through interfaces
  and `Options` instead of Effect services and logging. The JS truthiness
  rules for credentials, session IDs and assistant `error` fields are matched,
  and storage read errors or session run failures propagate by exception.

## Databricks provider plugin (`packages/core/src/plugin/provider/databricks.ts`)

- The three plugin transforms operate on an injected `databricks::Catalog`
  (providers, integrations, models) with an injectable environment lookup
  instead of the Effect plugin host and provider/integration/model services.
  Integration method replacement matches the upstream env-method rule
  (`type` equality); model compatibility is kept as `schema::Json` so an
  explicit `cacheFormat` overrides the `"anthropic"` default. Plugin host
  registration and runtime dispatch are not yet ported.

## Provider attribution plugins (`packages/core/src/plugin/provider/attribution.ts`)

- The shared rule engine operates on an injected `attribution::Catalog`
  (providers with package, activation, settings and headers) and a configured
  integration-ID set instead of Effect plugin/provider/integration services.
  `registeredPluginIds()` lists only the five attribution plugins implemented
  so far; the complete upstream `ProviderPlugins` registry (provider.ts) and
  plugin host dispatch are not yet ported.

## Repository parsing (`packages/core/src/repository.ts`)

- Reference parsing lives in `util/repository` with typed C++ exception
  classes instead of Effect tagged errors, and `parse` returns
  `std::optional<Reference>`. URL parsing implements the subset Node's `URL`
  provides for these git reference forms (authority/userinfo/port, file paths,
  percent-decoded hosts); cache paths use `std::filesystem::path`. The
  `RepositoryCache` service remains unported.

## Instructions engine (`packages/core/src/instructions/index.ts`)

- The engine lives in `schema/instructions` (`lazycode_schema`) because it
  instantiates schema codecs; `lazycode_util` underpins schema and cannot depend
  on it without a cycle. Sources are synchronous read callables and `read`
  evaluates them sequentially rather than with Effect's unbounded concurrency.
  `Unavailable`/`Removed` are typed variant alternatives (JSON `null` remains a
  value), initialization/duplicate/empty-render failures are C++ exceptions with
  the upstream messages, and `Values` is a `std::map` of key to hash. Canonical
  JSON hashing uses the existing `canonicalJson`/SHA-256 implementation.

## Reference instructions (`packages/core/src/reference/instructions.ts`)

- Guidance is built from an injected `Service::list` callback or
  `load(references)` adapter rather than the Effect Reference service; the live
  `Reference.Service` runtime in `reference.ts` remains unported. Name sorting
  uses stable bytewise `std::string` comparison instead of JS `localeCompare`
  (identical for the ASCII reference names covered by upstream tests).

## Agent instructions (`packages/core/src/instructions/agent.ts`)

- Implemented as `schema/agent_instructions`, closing one agent into a
  `core/agent` source. Focused tests cover the exact string wrappers,
  structured selected/unselected texts, switches, edits and removal; session
  context and instruction-state integration remain unported.

## Builtin instructions (`packages/core/src/instructions/builtins.ts`)

- The service takes injected clock, local environment and temporary-directory
  facts rather than live Location/Global/DateTime services; `localEnvironment`
  adapts `location::Info` plus git state. Date strings use `localtime_r` with
  fixed English weekday/month names, matching JavaScript `Date.toDateString()`.
  All four upstream cases and three focused branch/date cases pass.

## Permission policy and managed policy (`packages/core/src/permission/policy.ts`, `packages/core/src/managed-policy.ts`)

- Both modules live in `lazycode_schema` (`schema/permission_policy`,
  `schema/managed_policy`) because they depend on schema permission/config/
  machine/workspace/credential types; `lazycode_util` cannot depend on schema.
  Host case rules derive from the target platform (`win32`/`darwin`), with
  paired-machine case-sensitivity and local case overrides injected through
  `EvaluateOptions` exactly like upstream.
- `managed_policy::statements` takes an adapter document record carrying an
  explicit `integration` flag and optional organization rather than the
  upstream `ConfigIntegration.Document` entry type, which still lacks a ported
  `config/integration` document model. The `config::Entry` overload covers
  plain config documents and skips directory entries.
- `accounts` returns a `std::map` (sorted keys) instead of an insertion-ordered
  JS `Map`, keeping the last credential per integration. Focused tests mirror
  the pure upstream `config/policy.test.ts` cases; the full test row remains
  TODO because its plugin/provider/credential runtime cases are unported.

## Session helpers and Neon provider plugin (`packages/core/src/session/affinity.ts`, `packages/core/src/session/subagent-depth.ts`, `packages/core/src/automation/author.ts`, `packages/core/src/plugin/provider/neon.ts`)

- `subagent_depth::reached` takes the config entries and an injected session
  lookup instead of the Effect `Config` and `Session` services. The session
  lookup returns `std::optional<session::Info>`, matching upstream's optional
  parent lookup.
- `automation_author::Invocation` mirrors `ReturnType<typeof Permission.invocation>`
  using the port's `permission::Source`; the port source carries `messageID` and
  `id` without upstream's `type: "tool"` discriminator.
- The Neon plugin is a standalone catalog adapter (`applyIntegration`/
  `applyPlugin` taking a `Catalog` of integrations) rather than a registered
  plugin in a provider plugin host, which is still unported.

## Worktree directory, protected paths, file retention and bounded HTTP bodies (`packages/core/src/worktree/directory.ts`, `packages/core/src/filesystem/protected.ts`, `packages/core/src/file-retention.ts`, `packages/core/src/tool/http-body.ts`)

- `worktree_directory::canonical` returns `Result<AbsolutePath, DirectoryUnavailableError>`
  and takes the port's `fs_util::Service`, which now exposes an injectable
  `isDir` hook alongside `resolve`. `DirectoryUnavailableError` is a plain
  struct (tag string matches upstream) keeping the original input path.
- `filesystem_protected::names` returns an ordered `std::vector<std::string>`
  preserving the upstream insertion order used when spreading into search
  excludes, instead of `ReadonlySet`. `isHomeIn` exposes the explicit
  home/working-directory helper used by tests; `isHome` reads `HOME` and the
  process working directory.
- `file_retention::cleanup` takes injected mtime/remove callbacks plus explicit
  retention and current time in milliseconds, and processes files sequentially
  rather than with upstream concurrency 8. Stat/remove failures are ignored
  exactly as upstream `orElseSucceed`/`ignore`.
- `http_body::collectBoundedResponseBody` takes the raw content-length header
  and a pull-based chunk callback, returning `Result<std::string, std::string>`
  with the `tooLarge()` message as the error. Header parsing mirrors
  `Number.parseInt(..., 10)` + safe-integer/non-negative gating; allocation
  growth details are not observable and are not reproduced.

## Push crypto and DPoP proof helpers (`packages/core/src/push/crypto.ts`, `packages/core/src/oauth/dpop.ts`)

- `push_crypto` wraps OpenSSL 3 EVP APIs and returns `std::optional<Agreement>`
  from `agree`, matching the upstream Option for invalid/non-canonical base64,
  wrong point length/prefix or off-curve points. `ServerKey` is a move-only RAII
  key pair (`newServerKey`); `serverKeyFromPrivate` exposes the deterministic
  import used by the known-key interop test. `seal` takes a nonce span or
  generates a random 12-byte nonce and uses the upstream context/id AAD.
- `oauth_dpop` uses a plain `Key` struct with default `EC`/`P-256` fields.
  `key()` and `proof()` are synchronous wrappers over OpenSSL rather than
  WebCrypto promises. `ProofInput::iat` is a 64-bit integer in Unix seconds.
  Proof JSON is serialized with `nlohmann::ordered_json` to preserve the
  upstream field order, ES256 DER signatures from EVP are converted to the raw
  64-byte `R || S` JOSE form, and JWK import validates that the private scalar
  matches the public coordinates.
- The embedded URL parser supports special HTTP(S)/WS(S)/FTP URLs, lowercases
  scheme/host, drops default ports/userinfo/query/fragment and normalizes dot
  segments; non-special schemes are rejected as invalid DPoP target URLs.
  URL percent-encoding normalization beyond dot segments is not reproduced.

## LiteLLM OAuth, prompt-cache-key and thinking-signature helpers (`packages/core/src/oauth/litellm.ts`, `packages/core/src/plugin/provider/prompt-cache-key.ts`, `packages/core/src/session/thinking-signature.ts`)

- `oauth_litellm` lives in `lazycode_schema` because it depends on the
  credential structs and the util `gatewayURL` helper. `decodeSignIn` exposes
  `Json`, `credential::Metadata` and `optional<Metadata>` overloads, matching
  Effect schema struct decoding: required fields must be strings, known
  optional fields must be strings when present, and unknown keys are ignored.
  `acceptsLiteLLMToken` takes `optional<credential::Value>` and a `Json` URL so
  non-string runtime inputs fail closed like the upstream unknown input. Both
  pure upstream `acceptsLiteLLMToken` cases are ported literally; the plugin
  integration test row remains TODO.
- `prompt_cache_key` operates on a `std::map<string, provider::Info>` catalog
  rather than a plugin editor. It updates only the 12 audited provider IDs,
  setting `supportsPromptCacheKey = true` and preserving other compatibility
  fields. Plugin host registration is not ported.
- `thinking_signature::Service` uses an adapter `Resolved` carrying only the
  model ref, API base URL and language compatibility fields the service reads
  and edits. The route key uses provider/model/string base URL; a function base
  URL contributes the empty string as upstream. The service is a plain
  non-synchronized object rather than a global Effect node.


## Session settlement, identity and fork-notice helpers (`packages/core/src/session/interaction-settlement.ts`, `packages/core/src/plugin/identity.ts`, `packages/core/src/plugin/fork-notice.ts`)

- `interaction_settlement::settle` takes injected `Forms` and `Permission`
  callback structs mirroring the upstream service methods. Callback results
  carry `std::string` errors: lookup failures are returned and stop
  settlement, while per-item cancel and reject failures are ignored and
  iteration continues. Missing callbacks are rejected. The Form and
  Permission service implementations and plugin hooks remain unported, so
  this is a standalone adapter rather than a live location/session effect.
- `plugin_identity::identity` is the pure formatter only; the session
  context/compaction/generate hook that inserts the block at system index 1
  depends on the unported plugin host and model resolver.
- `plugin_fork_notice` exposes the exact notice text and a payload builder for
  the synthetic `msg_fork_notice_<sessionID>` message. The session fork hook
  that submits the message remains unported.


## Plugin source directory (`packages/core/src/plugin/source-directory.ts`)

- `fs_util::Service` now exposes `readDirectoryEntries` and `isFile` in
  addition to the existing hooks. Default directory listing uses
  `std::filesystem::directory_iterator` with `symlink_status`, preserving
  `SymbolicLink` entries instead of following them; hook failures throw
  `PlatformError` like the other injectable filesystem operations.
- `util::plugin_source_directory::discover` follows upstream: failed listings
  become empty, targets are sorted before filtering, regular `.ts`/`.js`
  files and all directories are included, and symlinks are included only when
  their path is a source suffix and resolves to a file, or when they resolve
  to a directory. Path joining uses `std::filesystem::path` for the Linux
  target. The plugin config source observer/consumer runtime remains unported.


## Claude context caps (`packages/core/src/plugin/provider/claude-context-caps.ts`)

- `provider_plugin::claude_context_caps` works on an adapter catalog
  (`provider id -> model id -> schema::model::Info`) rather than the live
  provider model editor. It implements the exact cap: only `family` strings
  starting with `claude` whose effective input window exceeds 432000 get
  `limit.context = 432000`, preserving input/output limits. Existing entries
  are mutated in place, so absent/removed models are never recreated.
- `inputWindow` mirrors the JavaScript truthiness fallback for zero/missing
  values (min when both are nonzero, otherwise the nonzero one). The plugin
  host and model editor registration remain unported, so the upstream
  provider-openai-context-caps integration test row stays open.


## OAuth redirect (`packages/core/src/oauth/redirect.ts`)

- `oauth_redirect` uses the existing `ai::route::endpoint::URL` parser (which
  already models WHATWG-style absolute URLs and URLSearchParams query
  decoding) instead of introducing a second URL stack. `pasted` trims ASCII
  whitespace, requires a valid absolute URL with authority, compares the first
  `state` value, prefers a non-empty `error_description` over `error`, and
  requires a non-empty `code`. Paste validation failures return errors;
  provider errors return a successful `Pasted` value with `error` set.
- `submit` is a callback adapter because the port has no Effect Deferred
  runtime: paste failures return without invoking either callback, provider
  errors invoke `failed`, and codes invoke `received`. The loopback HTTP
  server, MCP sign-in flow, and Deferred settlement remain unported.


## Session hook message (`packages/core/src/session/hook-message.ts`)

- `schema::session_hook_message` works on generic `Json` message objects
  instead of the typed Effect Message structs, because hooks receive plain
  message values and the plugin hook runtime is not yet ported. It applies the
  same own-key rules: `toHook` removes `native` (including null values) and
  writes `providerMetadata`, overwriting an existing one; `fromHook` removes
  `providerMetadata` and writes `native` only when `native` was not already
  present, preserving an existing native value even if null. The top-level
  message and every object in its `content` array are renamed; all other
  fields, including stored `metadata`, are preserved. Malformed non-object
  messages or content fields are left as-is rather than throwing. The hook
  registration path in `plugin/hooks.ts` remains unported.


## Schema re-export shims (`session/schema.ts`, `session/message.ts`, `session/event.ts`, `plugin/rpc.ts`)

- These TypeScript modules only re-export symbols from the shared schema
  package. Their C++ equivalents are the already-ported `schema::session`
  (`session.hpp/.cpp`, with `namespace event = session_event`),
  `schema::session_message`, `schema::session_event`, and `schema::rpc`
  headers and codecs. No new runtime code is needed for these rows; the
  existing schema test suites exercise the underlying codecs and identifier
  helpers.


## Model setting inheritance and provider package metadata (`model/inherit.ts`, `provider-packages*.ts`)

- `provider_package_metadata` ports the generated provider/api/auth table
  (133 entries), legacy alias, keyless auth allowlist, OAuth token key rule,
  and the `packageName` normalization from `aisdk-native.ts`. The dynamic
  module-loading entries (`load`) from `provider-packages.ts` remain unported
  because the provider package runtime does not exist yet; those ledger rows
  stay TODO. `model_inherit` therefore provides the complete
  `inheritedSettings` behavior on `schema::provider::Info/Settings` and the
  `transcriptionEntrypoints` map. Bedrock settings are removed from the
  provider settings' arbitrary `rest` map (none of those keys are named
  schema fields); Alibaba keeps `region`, all other targets drop the full
  regional AWS key set.

## AI SDK native package rewrite (`packages/core/src/aisdk-native.ts`)

- `aisdk_native` represents the rewrite target/settings as generic `Json`
  values, matching the upstream `rewrite(target, context)` signature, instead
  of the full model/provider TypeScript types. `Provider.builtinPackages` is
  represented by `provider_package_metadata::all()`. JSON output key ordering
  follows `nlohmann::json`'s sorted object keys; upstream JS object insertion
  order for headers such as `X-Provider-API-Keys` is not preserved. Header
  merging is case-insensitive as upstream and preserves the later entry's
  casing.

## Skill instructions (`packages/core/src/skill/instructions.ts`)

- The guidance source builder and `Skill.available(skills, policy)` filtering
  are ported directly. The `SkillInstructions.Service` is represented by an
  injected `Service` whose `list` callback supplies skills; the Location-scoped
  Skill state service/node remains unported. Skill entries are sorted by ID
  using byte order, matching `localeCompare` for the lowercase IDs used by
  skills.

## MCP instructions (`packages/core/src/mcp/instructions.ts`)

- `mcp_instructions` owns the guidance source and visibility filtering over an
  explicit `Snapshot` (direct tool definition names and optional Code Mode
  catalog) plus injected server instructions/tools, mirroring
  `McpInstructions.load`. The `Tool` registry snapshot, `Mcp.Service` runtime
  and Location node remain unported; the pure `Codec` for summaries is
  provided. Tool/namespace normalization matches `McpTool.namespace/name`.

## Core filesystem test suite (`packages/core/test/filesystem/filesystem.test.ts`)

- All 26 literal upstream cases run against the already-ported `src/util/fs_util.*`
  helpers. `fs_util::Hooks` gained an injectable `exists` callback and `Service`
  gained a member `up(options)` so the first-match spy case can observe existence
  checks through the service, matching the upstream `FSUtil.layer` behavior; the
  free `up` delegates to a default `Service`.
- JSON failure is checked by catching `fs_util::FileSystemError` (with method
  `readJson`) rather than Effect's tagged error channel. The `packages/core/src/filesystem.ts`
  FileSystem service row remains TODO because its Location/Environment/Search
  integration is unported.

## Protocol media input (`packages/ai/src/protocols/utils/media-input.ts`)

- `media_input` models the browser `FormData`/`Blob` pair locally
  (`FormData::Part` holds either text or an owned `Blob` with optional
  filename) because the route media layer has no multipart request body
  abstraction yet. Upstream's `Blob` copies its `ArrayBuffer`; `blob()` copies
  bytes the same way.
- `appendFields` iterates the merged record in `schema::Json`'s sorted key
  order, whereas upstream `Object.entries` preserves insertion order; part
  ordering for fields from one record can differ. Scalar values are
  stringified with JS `String(value)` semantics (booleans `true`/`false`,
  integral floats without `.0`), while non-integral numeric formatting follows
  nlohmann JSON output rather than exact ECMAScript `Number::toString` in
  extreme cases. Non-scalar values use `encodeJson`.
- `query` treats absent keys as omitted (`undefined` has no JSON
  representation); `null` is not a scalar and is rejected like any other
  non-scalar. When several keys are invalid, the reported key is the first in
  sorted key order, not JS insertion order.
- `Invalid` callbacks receive a `schema::Defect` with name `"Error"` for
  base64 decode failures (`std::invalid_argument::what()` message), matching
  the port's other error-cause constructions; error message text matches
  upstream. `shared::invalidRequest` gained an optional cause parameter.

## Gemini generate/embed content (`packages/ai/src/protocols/utils/gemini-generate-content.ts`, `gemini-embed-content.ts`)

- Upstream's `chunk(part)` schema factory is replaced by the decode-only
  `decodeChunk<Part>(Json)` template, plus the `Chunk<Part>` struct; there is
  no separate encode path because no caller encodes a Gemini chunk.
- `UsageMetadata` keeps unknown fields in `rest`, and `nativeMetadata` only
  emits `finishReason`/`modelVersion`/`responseId` when present (JSON cannot
  represent JS `undefined` properties). Usage `native.google` is the decoded
  metadata re-encoded with `rest`; malformed/absent lenient fields are omitted.
- `SafetySetting` fields are plain strings, accepting the documented values
  and any provider-defined string at runtime.
- Embedding `Content.parts` stores JSON part objects (`{"text":...}` or the
  `mediaPart` `fileData`/`inlineData` object), matching the wire shape since
  embed content is built directly as JSON.
- `route::media_protocol::Mode` (`generate`/`stream`) was added to the port's
  media-protocol header for `path`/`frames`.

## Bedrock media lowering (`packages/ai/src/protocols/utils/bedrock-media.ts`)

- `bedrock_media::lower` returns the Bedrock Converse wire blocks as
  `std::vector<schema::Json>` rather than typed `ImageBlock`/`AudioBlock`/
  `VideoBlock`/`DocumentBlock` structs; block shapes and key names match the
  upstream JSON wire format.
- MIME lowercasing is ASCII-only (media types are ASCII); audio MIME lookup
  splits on `;` and trims ASCII whitespace before lookup, matching upstream.
  Invalid base64 surfaces as a `schema::InvalidRequest` with message
  `"Bedrock Converse media data must be valid base64"` and a `Defect` cause
  carrying the decode error text. Base64 payloads are canonicalized by
  decoding and re-encoding with the port's base64 utilities.
- Document label sanitization matches upstream regex behavior for ASCII and
  collapses runs of disallowed/whitespace characters to single spaces before
  truncating to 200 characters; non-ASCII bytes are replaced by spaces and
  collapse with any adjacent spaces. Document labels use the same sorted set
  bookkeeping passed by reference so collisions receive ` 2`, ` 3`, ... suffixes.

## Gateway protocol wrapper (`packages/ai/src/protocols/utils/gateway-protocol.ts`)

- `gatewayProtocol` is a header-only template over JSON-body protocols
  (`Event` must be `schema::Json`); typed provider event protocols cannot use
  it directly. `extend` was generalized so a patch may change the body, event
  and parser-state types; a type-changing patch must supply `stream`/`from`
  at runtime (the generic branch cannot enforce this at compile time when the
  patch holds `std::optional` members).
- Body merging is a shallow top-level object spread (`prepared.body` overrides
  the inner body), matching upstream object spread; non-object bodies are
  treated as empty objects before merging.
- Gateway metadata extraction accepts only JSON objects for
  `provider_metadata`, `gateway` and `choices[].delta`; malformed values are
  ignored. A malformed element in `choices` drops the entire `choices` array,
  matching the lenient upstream schema. `mergeJsonRecords` deep-merges nested
  objects and returns nullopt when all sources are absent.
- Metadata is attached to finish events only when the emitted batch contains a
  `schema::Finish`; existing non-object `native` metadata is replaced by an
  object holding `gateway`, and `{}` gateway metadata is still attached when
  present.

## Google and Vertex embedding protocols (`packages/ai/src/protocols/google-embed-content.ts`, `google-vertex-embed-content.ts`)

- Response decode errors use the port's `schema::Defect` cause wrapping the
  codec failure text, like other media decoders; message text and raw body
  preservation match upstream. Decoded `UsageMetadata` is re-encoded through
  its codec into `native` so unknown metadata fields survive.
- Vertex `embedContent` omits `content`/`embedContentConfig` when the request
  has no values or options; the embedding route validates non-empty values
  before reaching the protocol.
- The upstream `embedding.test.ts` and provider media-entrypoint rows remain
  TODO because the Google/Vertex provider facades and Vertex `:predict`
  embedding models are not yet ported.

## Z.AI and Alibaba Messages/Chat dialects (`zai-messages.ts`, `alibaba-messages.ts`, `zai-chat.ts`, `alibaba-chat.ts`)

- Option decoding uses the port's `ObjectDecoder` with explicit object-shape
  checks for nested records; unknown fields are ignored and JSON `null` is
  rejected for optional fields, matching the upstream Effect schemas'
  rejection of `null` in optional slots. The runtime-open `knownString`
  fields accept any string.
- Dialect builders erase a base body field when the corresponding upstream
  option is `undefined` (for example `thinking`, `tool_stream`,
  `response_format`, `thinking_budget`, `search_options`) because spreading an
  explicitly `undefined` value overwrites the base property and JSON
  serialization drops it. Messages dialects remove `thinking` from the native
  request before invoking the Anthropic base builder.
- Integral numeric wire values (`budget_tokens`, `thinking_budget`, `top_k`)
  are emitted as JSON integers so `dump()` matches JavaScript's
  number-to-string output for whole numbers.
- Z.AI Chat's GLM version check and Alibaba's `qwen` model-ID check fold case
  and compare digits with ASCII-only rules; non-ASCII characters pass through
  without Unicode case folding.
- `utils::cache::cacheControl()` exposes the fresh four-breakpoint budget as a
  callable matching OpenAI Chat's `LoweringOptions::cacheControl`; callers
  construct it per request so budgets do not leak across requests.
- Focused tests cover the dialect option validation, body mapping and
  erasure, Messages thinking budgets, Chat cache/audio lowering, capability
  lookup, API metadata and unknown-native-key merging; no literal upstream
  protocol test file exists for these four modules, so the source rows are
  marked DONE with focused tests while provider/recorded integration rows
  remain TODO.

## Local provider discovery (`packages/core/src/plugin/provider/{local,lmstudio,vllm,ollama}.ts`)

- Discovery listings sort with stable bytewise `std::string` comparison
  instead of JS `localeCompare` (identical for the lowercase keys/IDs in the
  upstream fixtures; mixed-case ordering can differ from a locale collation).
- `LocalModel.context` is `std::optional<int64_t>`: null and absent both map
  to no context, and a positive Ollama `model_info` numeric value is truncated
  to an integer. Ollama scans `model_info` keys in `Json`'s sorted order
  rather than JSON insertion order when several `.context_length` keys exist.
- `configured` validates http/https URLs with the `util::Url` WHATWG subset;
  endpoint roots omit URL userinfo, and special-scheme URLs without `//` are
  not repaired into absolute URLs.

## SAP AI Core factory options (`packages/core/src/plugin/provider/sap-ai-core.ts`)

- Upstream builds `{ deploymentId: process.env.AICORE_DEPLOYMENT_ID,
  resourceGroup: process.env.AICORE_RESOURCE_GROUP }`, which keeps keys
  whose environment value is `undefined`. The C++ helper omits absent
  environment keys from the returned JSON object because JSON has no
  `undefined`; present values, including empty strings, are retained.

## Amazon Bedrock profile helpers (`packages/core/src/plugin/provider/amazon-bedrock.ts`)

- Profile names are trimmed with ASCII whitespace and sorted bytewise rather
  than JS Unicode `trim()` plus UTF-16 `toSorted()`; upstream fixtures use
  ASCII profile names.

## Poe OAuth helpers (`packages/core/src/plugin/provider/poe.ts`)

- Token key trimming and whitespace rejection use ASCII whitespace rather
  than JS Unicode `trim()`/`\S`; callback query parsing and authorize URL
  encoding reuse `util::Url`.

## OpenAI subscription model helpers (`packages/core/src/plugin/provider/openai-subscription-models.ts`)

- `listed` is a `std::map` of own keys rather than a JS object record, so
  prototype-named base ids do not resolve; duplicate slug entries keep the
  last value as `Object.fromEntries` does, and tier id sorting is bytewise
  rather than UTF-16 `toSorted()` (duplicates are retained).

## Config entry observer helper (`packages/core/src/config/plugin/entry-observer.ts`)

- Directory source matching joins POSIX paths with `/` and compares via the
  lexical absolute `fs_util::contains` (Node `path.relative` semantics);
  Windows path variants are not modeled on the Linux target.

## Identity helper (`packages/core/src/identity.ts`)

- Header maps and provider/identity maps are `std::map` (sorted by key)
  rather than JS insertion-ordered objects/Maps; `referenced` returns a
  `std::set` so insertion order of ids is not preserved.
- `providers` accepts a document filter instead of an `instanceof`
  `ConfigIntegration.Document` check because port config entries do not carry
  the integration-document marker yet; without a filter every document is
  included.
- JWT payload base64url decoding mirrors Node's lenient decoder; claim
  validation rejects null/mistyped optional claims as Effect Schema does.
  Command stdout trimming is ASCII whitespace, and `expires_at` string parsing
  reuses `go_refusal::parseDate` (ISO 8601 timestamps; JS `Date.parse` also
  accepts broader date formats).
- `signIn`, refresh, the command token cache and the Effect Service/Layer
  wiring remain unported runtime pieces.

## ETag helper (`packages/server/src/middleware/etag.ts`)

- Whitespace trimming and case folding in `apply`'s header helpers are ASCII
  (matching HTTP field syntax); JS `String.prototype.trim`/`toLowerCase` also
  handle non-ASCII whitespace and Unicode case mappings. Cache-Control
  `no-store` matching mirrors the upstream regex for ASCII whitespace.
- The pure helper models the response as status/headers/body kind plus bytes
  and returns an `Applied` value; the actual `HttpMiddleware` wrapper,
  304 empty-response construction and response header mutation remain to be
  wired into the server runtime.

## Modal models (`packages/core/src/modal/models.ts`)

- `derive` returns `std::map` ordered by model id rather than a JS `Map` in
  remote arrival order; duplicate remote ids still let the later entry win.
- `load`/`get` return `Result<..., std::string>` instead of Effect's typed
  HTTP/schema/timeout failures. The 3 second timeout is applied to the
  platform HTTP request; JSON decoding happens immediately after the response
  and is not separately timed.
- Pricing string conversion mirrors JS `Number()` for decimal, radix
  (`0x`/`0b`/`0o`), empty and `Infinity` spellings before multiplying by
  1,000,000 and checking finiteness. `limit` truncates toward zero like
  `Math.trunc`, then falls back when negative or not finite; values beyond
  `int64_t` range also fall back because the port stores integer limits.

## MCP socket client (`packages/core/src/mcp/socket-client.ts`)

- The default parser is a portable baseline JSON-RPC 2.0 envelope validator
  instead of the MCP SDK schema codec: it accepts request/notification frames
  (`method`, optional string/integer `id`, optional object `params`) and result
  or error responses (`object result`, or error with integer `code` and string
  `message`), rejects batches, and does not strip unknown fields. The MCP SDK
  parser is injectable through `make(socket, parser)`.
- Promise results (`start`/`send`/`close`) are modeled as
  `Result<void, Error>` and callbacks are invoked synchronously; an incoming
  socket callback or parser failure is not scheduled on a microtask.
- The upstream fast-check property test is ported with deterministic
  `std::mt19937` seeded to 60694 and 300 runs of up to 20 ops, but its op
  distribution and shrinking are not the fast-check generator. The second
  upstream case carrying an MCP session between SDK client and server remains
  pending with the MCP SDK runtime.

## Optimize plugin prompt transform (`packages/core/src/plugin/optimize.ts`)

- The nine `system-prompt/*.txt` assets are embedded verbatim as string views.
  Model ID/family/name matching folds ASCII only, while JS `toLowerCase()` also
  performs Unicode case mapping; model identifiers are expected to be ASCII.
- The OpenAI Astra version check ports the regular expression
  `/gpt-(\d)(?:[.-]?(\d+))?-astra\b/` using ASCII digits/word characters and
  compares the minor version by significant digits, preserving the greedy
  optional group and backtracking results.
- Rules are exposed as function-pointer descriptors with per-plugin vectors and
  registration-order `allRules()`. Effect plugin creation, session
  context/compaction/generate hook registration, catalog model resolution and
  WeakMap step cache, agent `system` gating, and the shared model-list count
  with the identity plugin remain unported runtime wiring.
- `combine` ports `trimEnd()` using JavaScript whitespace code points for UTF-8
  rendered templates and strips only leading `\n` bytes from the tail. The
  focused tests cover the upstream model-selection expectations through
  `apply`/`applyRules`; the ten literal Effect hook test cases stay tracked as
  pending until the plugin host runtime exists.

## Location watcher policy (`packages/core/src/filesystem/location-watcher-policy.ts`)

- The port exposes a synchronous `Policy` whose `transform`, `observe`, `batch`,
  and `reload` operations use `std::function` callbacks and a
  `Registration::dispose()` method instead of Effect scopes and `State` runtime
  effects. Nested batches join the active batch; pending notifications coalesce
  to one state notification and run after the outermost batch work completes.
  Observer notification snapshots the listener registrations, skips listeners
  disposed during the cycle, and reads `current()` per listener so reentrant
  transforms reach later listeners. If batch work throws, pending notifications
  still run before the exception is rethrown.
- The app-node service layer and watcher integration remain unported runtime
  wiring; the two literal upstream policy cases pass through this synchronous
  policy API.

## Plugin GUI file scanner (`packages/core/src/plugin/gui.ts`)

- The scanner exposes injectable `Hooks` (`realPath`, `readDirectory`, `stat`,
  `readFile`) with real filesystem defaults so limit, symlink, and decode
  behavior can be tested without native directory ordering. Returning
  `std::nullopt` or throwing mirrors the upstream promise `catch` fallbacks
  (`readDirectory` becomes empty). Result shape is `{files}` or `{error}` via a
  `ReadResult` struct; on limit errors `files` is empty.
- `decodeUtf8` matches Node `TextDecoder("utf-8", {fatal: true})`: one leading
  UTF-8 BOM is stripped, later/mid-string BOMs remain U+FEFF, NUL is valid, and
  overlong, surrogate, out-of-range, incomplete, lone-continuation, and bad
  continuation sequences fail and cause the file to be skipped without counting
  toward total bytes. Byte counts use raw file bytes including any BOM.
- Symlink containment uses lexical `fs_util::contains` against the canonical
  root, canonical visited dedup uses `std::set` of real paths, entries are
  walked in `readdir` order, and output is sorted byte-wise by relative path.
  Upstream GUI integration tests (`plugin.test.ts`, `module.test.ts`) remain
  tracked separately until the plugin module/GUI bundle serving runtime exists.

## Tool file diff (`packages/core/src/tool/plugin/file-diff.ts`)

- The helper ports jsdiff 8.0.4's `LineDiff` tokenization, Myers path search,
  `structuredPatch` default `context: 4`, and `formatPatch` default
  `INCLUDE_HEADERS`. Inputs are byte strings: line separators and newline
  slicing are ASCII-compatible with JS, while JS UTF-16 code-unit indexing
  only matters for non-ASCII suffix slicing, which these patch paths do not
  perform on arbitrary character offsets.
- The upstream literal case compares against real `createTwoFilesPatch` and
  `diffLines` 8.0.4 outputs. Those outputs for the upstream corpus (14 explicit
  texts and 40 deterministic generated texts) are stored in
  `tests/fixtures/file_diff_reference.json.zst` and decompressed by the test
  through `util::codemode_zstd`; this keeps the production port free of a
  jsdiff dependency while preserving the exact equality check.
- `fileDiff` returns the existing `schema::file_diff::Info` struct and honors
  the optional status argument (`modified` by default).

## Code Mode diffs (`packages/core/src/codemode/diffs.ts`)

- The collector is a synchronous C++ object with a `changed` callback in place
  of the Effect `Service`/`changed` effect; `record`, `written`, `appended`,
  `around`, and `changes` take the collector directly (nullable for the global
  optional-service helpers). All ordering, budget, cap, no-op overwrite,
  created-file line counting, and result-decoding behavior matches the
  upstream literal cases.
- `File.additions`, `File.deletions`, and `State.budget` use `double` to match
  Effect `Schema.Number`; JSON encoding writes numbers directly and decoded
  State files require a status, reject null optional fields, ignore extra
  fields, and preserve absent optional keys. The diff counts supplied by
  `tool_file_diff::fileDiff` are converted from `int64_t`.

## Core State (`packages/core/src/state.ts`)

- `src/schema/state.hpp` is a header-only synchronous port. `get()` returns a
  `std::shared_ptr<const State>` so earlier retained values stay valid across
  later rebuilds (upstream values are immutable snapshots too). Transforms are
  replayed in registration order with an `Editor&` shared across callbacks in
  each rebuild.
- Effect batches, shutdown, groups, `inherit`, and `changes` are synchronous
  callables/callbacks. Group `report` receives `(Failure, refresh)` where
  `refresh` runs the unique affected-State notifications. `reconcile` takes the
  owning root's closed flag plus a fork function returning a
  `ReconcileResult` (success/failure/interrupted).
- Fiber interruption is modeled with the `Interrupted` exception: it is thrown
  by test/runtime adapters during a notification or batch body, commits already
  registered transforms, stops remaining observers, and never rolls back.
  Ordinary body/observer failures aggregate in `BatchFailure`. The optional
  `Registration*` out-parameter on `transform` models a Scope finalizer capturing
  the registration when notification is interrupted before `transform` returns.
- `changes` compares caller-supplied serialized projection strings (the caller
  uses JS-compatible JSON serialization). The two upstream FastCheck property
  tests run over 300 deterministic seeded traces each rather than FastCheck's
  random runners.

## Location service map (`packages/core/src/location-service-map.ts`)

- `src/schema/location_service_map.{hpp,cpp}` ports `canonical(ref, win32Host)`
  with a direct implementation of Node's `path.posix.normalize` /
  `path.win32.normalize` and `path.parse(...).root` trailing-separator rule,
  including UNC, device-root and CVE-2024-36139 behavior. The one-argument
  overload uses the host platform like upstream's `process.platform` check.
  Outputs were differential-checked against Node for 3,025 path inputs in both
  POSIX and Win32 modes.
- `settle` is a header template over callbacks returning `Result<void,E>`.
  Builds run sequentially in the caller's context (upstream runs them
  unbounded-concurrently in scopes) and `logInfo(count)` replaces
  `Effect.logInfo("location services reloaded", { count })` on success. Every
  build still runs before the first failure is returned.
- The Effect `LayerMap`/service implementation, private instances, `onBoot` and
  scope lifecycle remain runtime wiring and are not part of this helper.

## Event logger (`packages/core/src/event-logger.ts`)

- `src/schema/event_logger.{hpp,cpp}` is a synchronous helper over event JSON
  values. `listen(subscribe, log)` takes an injected `subscribe(listener)`
  returning its unsubscribe function, mirroring `Bus.listen`; the returned RAII
  `Subscription` invokes that unsubscribe once on close/destruction like the
  Effect layer finalizer. `Log` receives `Entry{message="event", fields={"event":
  event}}` in place of `Effect.logInfo("event", { event })` and structured
  Logger formatting.
- The literal `event-logger.test.ts` case runs against an in-test FakeBus and
  actual schema event definitions for payload shapes; the full
  Bus/Database/AppNode/Effect Logger runtime integration remains TODO.

## Plugin update (`packages/core/src/plugin/update.ts`)

- `src/schema/plugin_update.{hpp,cpp}` is an async helper using the ported
  `util::keyed_mutex::KeyedMutex` and injected npm `check`/`update` callbacks.
  `tick()` models one elapsed 24-hour interval and emits the incremented cycle
  to an injected interval listener; the scoped timer and unsupported-service
  gate remain runtime wiring. Change/interval `PubSub` streams are represented
  by injected listeners and optional warning callback in place of Effect's
  `logWarning("failed to check plugin update", { target, cause })`.
- `check` catches callback failures/exceptions, logs the warning, and keeps the
  previous outdated value, matching `Effect.option` plus fallback. `update`
  catches callback failures the same way and always publishes the final
  `updating=false` change, clearing cached status before that notification only
  on success. Stream fan-out, scoped timer, and `Effect` service layering remain
  TODO.

## Formatter (`packages/core/src/formatter.ts`)

- `src/schema/formatter.{hpp,cpp}` is a synchronous helper over the ported
  `schema::state` primitive. `Info` carries a shared identity so successful
  command resolutions cache per formatter like the upstream `WeakMap`; a false
  result is not cached, and `reload()` replays transforms to create fresh
  `Info` values. `Info::enabled` is a synchronous callback returning
  `std::optional<Command>` (`nullopt` for false) rather than an Effect.
- `Service::file` takes `{absolute, local}` and uses a synchronous injected
  process runner returning `{failed, error, exitCode}` in place of
  `AppProcess.Service`; logging callbacks receive structured
  `{level, message, fields}` entries matching the three upstream log calls.
  The server `Location`/`AppProcess` layers, built-in/config plugin wiring,
  Effect fibers and the literal `formatter.test.ts` /
  `formatter-target-environment.test.ts` runtime cases remain TODO.
- `$FILE` replacement mirrors JavaScript `String.prototype.replace` with a
  string pattern: only the first occurrence in each argument is replaced and
  `$` patterns in the replacement path are expanded.

## Formatter builtins (`packages/core/src/formatter/builtins.ts`)

- `src/schema/formatter_builtins.{hpp,cpp}` ports `make(input)` with the same
  26 entries, order, extensions, `BUN_BE_BUN=1` environments and resolution
  rules. `findUp`, `readJson`, `readText`, `npmWhich`, process probes and
  executable lookup are synchronous injected callbacks (`std::optional` for
  missing Effect options); defaults use `util::fs_util` and `util::which`.
  Exceptions from callbacks behave like Effect failures and disable that
  formatter, while process probes use the effect-option behavior.
- Upstream's async `Npm.which` and `AppProcess.run` layers are not wired here;
  `ConfigFormatterPlugin` integration will supply them alongside the Formatter
  service. `formatter.test.ts` runtime cases remain TODO.

## Tool input repair (`packages/core/src/plugin/tool-input-repair.ts`)

- `src/schema/tool_input_repair.{hpp,cpp}` ports the complete pure repair
  algorithm, `renameCwd`, `bash`/`Bash` -> `shell` alias selection, qualified
  Code Mode target lookup, `toolExpression` and the `<tool-repair>` note text.
  `before` models execute.before and returns an optional `Note`; because C++
  values cannot preserve the upstream `WeakMap` keyed by input reference,
  callers pass the returned note to `afterNote`/`withNoteContent`/
  `failureMessage` instead of relying on identity lookup. Effect plugin hook
  registration and Tool runtime `definition()` wiring remain pending.
- Upstream identity assertions map to `Result::changed`: an unchanged repair
  keeps `changed == false`, while any copied/repaired node sets it. Tests also
  compare values and check nested helper calls directly; pointer identity of
  untouched nested containers is not representable in the value-based JSON
  model.
- Coerced integral numbers are stored as JSON integers (matching JavaScript
  `JSON.stringify` output) and non-integral finite numbers as doubles.
  `withNoteContent` falls back to `util::canonicalJson` for non-string tool
  output, inheriting its sorted-key and number-format divergences documented
  above. The unit tests cover the 15 literal upstream cases through a pure
  `run` adapter; `tool-input-repair-integration.test.ts` remains TODO.

## Tool output (`packages/core/src/tool-output.ts`)

- `src/schema/tool_output.{hpp,cpp}` ports the constants, pure helpers
  (`fileName`, `textOf`, `splitCharacter`, `formatSize`, `keepEnds`,
  `cutNote`, `newlinesIn`, `truncateText`) and a synchronous State-backed
  `Service` rooted at `<dataRoot>/tool-output`. Filesystem operations, the
  millisecond clock and save warnings are injectable (`Fs`, `Hooks`); defaults
  use `std::filesystem`/`util::fs_util` and the system clock. Filesystem
  failures throw exceptions and save failures are reduced to their first line
  with `E[A-Z]+: ...` text matching the upstream preview regex.
- Upstream Effect `Layer`/AppNode/FSUtil/Global wiring and the forked cleanup
  fiber are not wired here. `Sweeper` models the cleanup layer synchronously:
  it runs the startup sweep, arms one hourly sleep only while retained files
  remain, coalesces wakes like the capacity-one sliding queue, and advances
  only through explicit `advance(milliseconds)` calls. `Service` starts its
  sweeper in the constructor; the Effect runtime still needs to connect shell
  and plugin callers and the real timer.
- `truncate` returns a normalized `Result` value, so upstream identity
  assertions (`toBe` on skipped outputs) are represented by value equality;
  metadata with a `truncated` key (including null/false) is returned unchanged.
  Cleanup returns the count internally and lists only `tool_` + 12 lowercase
  hex entries by mtime older than seven days, using the same retention helper.
- The 14 literal `tool-output.test.ts` cases run against real temporary files
  through the synchronous store/sweeper adapter; TestClock and `trackSleeps`
  assertions map to initial pending/total counts, save arming, one-hour
  advance cleanup, and no extra sleeps on later advances.

## Code Mode catalog and instructions (`packages/core/src/codemode/catalog.ts`, `instructions.ts`)

- `src/schema/codemode_catalog.{hpp,cpp}` and `src/schema/codemode_instructions.{hpp,cpp}` port catalog building, the sorted listings, folded namespace markers, the 2,000-token `other` budget, block/catalog codecs, legacy catalog decoding, render/update, and the `make` instruction definition. The header embeds the exact search signature computed from the upstream Effect 4.1.0 schema; no trailing newline follows the signature.
- Catalog decoding tries the rendered `{header, blocks}` layout first and falls back to the legacy `{total, namespaces}` layout, converting it with the same read-only transform as upstream. Encoding always emits the rendered layout, matching upstream where the legacy layout is not encodable.
- `update` chooses between a delta and a full replacement using `std::string::size()` (UTF-8 bytes). Upstream compares JavaScript UTF-16 code-unit lengths, so for non-ASCII tool descriptions the replacement threshold can differ slightly; model-facing catalog content is predominantly ASCII and all upstream cases match.
- The instruction source is wired through the synchronous C++ instructions engine (`util::instructions::Definition`). Upstream's Effect `Instructions` layer and branded Effect Schema runtime are not ported; callers use the same `read`/`diff`/`renderInitial`/`renderUpdate` flow directly.
- The final `instructions.test.ts` case ("stores a canonical sorted snapshot...") runs against a canonical inventory adapter instead of the live `Tool.Service` snapshot because the Tool service/AppNode layer is still unported; registration-order independence is verified at the catalog-inventory level.

## Config session-search plugin (`packages/core/src/config/plugin/session-search.ts`)

- `config_session_search_plugin::Plugin` is the synchronous helper equivalent of the Effect plugin: callers inject `enabled` (`Flag.enabled("sqlite_fts")`) and `start` (`SessionSearchBuild.start`), call `apply()` at load, and forward published `Flag.changes` batches to `onChanges`. Batches that do not name `sqlite_fts` are ignored, matching the upstream stream filter.
- The store adapter in the test follows upstream `Flag.refresh`: it publishes a batch only when an enabled state flips, so an unchanged config refresh does not call `build.start` again. The helper itself calls `start` on every enabled apply, mirroring the plugin calling `build.start` directly; upstream idempotence comes from `SessionSearchBuild`'s latch. Effect plugin host, PubSub stream capture and the real build service remain unported.

## Config identity plugin (`packages/core/src/config/plugin/identity.ts`)

- `config_identity_plugin::apply` performs the config-to-integration transform: it folds identities and provider identity references with `identity::configured`/`identity::providers`, marks each known provider integration, updates the integration name for OIDC identities when the provider sets one, and calls `methodUpdate` with the `Identity.signIn` inputs (`required: true`) using the upstream "first" insertion flag. Command identities only mark the integration; providers naming an unconfigured identity are skipped.
- The editor is an injectable callback struct rather than the Effect Integration editor. `Identity.signIn` itself (OIDC method implementation, status/authorize/refresh/labeling) and `ConfigEntryObserver`/plugin host wiring remain unported. Providers are iterated in sorted ID order because C++ `std::map` backs both the config providers map and `identity::ProviderMap`; upstream uses object/Map insertion order.

## Request tracing (`packages/server/src/request-tracing.ts`)

- `request_tracing::redactedUrlParams()` carries the Effect 4.1.0 `UrlParams.CurrentRedactedNames` defaults in upstream order followed by `auth_token` and the protocol machine-file `ticket` query name; `AUTH_TOKEN_QUERY` is defined beside it in the absence of the server authorization middleware. `withoutParentSpan` is re-exported from `util/tracing`, whose thread-local `SpanContext` is the C++ analog of Effect's `Tracer.ParentSpan` context entry.
- The upstream test file's two cases exercise Effect's HTTP tracer middleware and a live `ServerProcess`; neither the tracing middleware nor server process runtime exists here yet, so the test row remains TODO while focused constants/helper cases verify this row.

## WellKnown plugin (`packages/core/src/wellknown/plugin.ts`)

- `wellknown_plugin::apply(entries, editor)` preserves the upstream integration transform: for each wellknown snapshot entry with `manifest.auth`, it updates the integration name to `new URL(entry.origin).hostname` and then calls `method.update` with the login command method built from `auth.command`. `originHostname()` mirrors WHATWG hostname rules (lowercased, port and userinfo dropped, IPv6 brackets kept) and throws `std::invalid_argument` where `new URL` would throw.
- The Effect plugin body's `WellKnown.Service` fetch, integration transform registration, and `Bus` subscription that reloads the integration on `WellKnown.Event.Updated` are runtime wiring not yet ported; the helper receives entries directly. There is no upstream plugin-specific test file, so focused tests in `wellknown_plugin_test.cpp` cover the helper while `wellknown.test.ts` remains TODO.

## Config policy plugin (`packages/core/src/config/plugin/policy.ts`)

- `config_policy_plugin::apply(statements, accounts, suppliers, editors)` ports the plugin's four transforms over plain list/remove editor callbacks: providers denied by `provider.use` or `integration.use` are removed (collecting only `activation == "enabled"` IDs for the upstream debug log), web search providers are denied by `websearch.use` or by their own integration ID, and MCP servers/skills by `mcp.use`/`skill.use`. The well-known origin supplier map is passed directly because the port's `config::Entry` has no `WellKnownDocument`/`IntegrationDocument` variant yet; `managed_policy::Document` remains the policy adapter.
- `CredentialObserver` reproduces the upstream account-map comparison and reload signal on credential updates/switches. Effect's `Bus` subscription, `State.batch` reload of provider/websearch/MCP/skill services, `ConfigEntryObserver` wiring, and `Effect.logDebug` runtime are pending; `config/integration.ts` and `policy.test.ts` remain TODO.

## Session command (`packages/core/src/session/command.ts`)

- `session_command::execute` ports the adapter: it awaits plugin activation, then executes the named command through `util::command::Registry` with the session ID, prompt text/attachments, and the upstream delivery default `steer`. Effect `Instance.Service` provisioning and the `Plugin`/`Command` service layers remain runtime wiring; focused tests cover invocation construction, activation order, delivery override, and error propagation. Upstream has no dedicated `session/command.ts` test file; session runtime tests remain TODO.

## Session skill (`packages/core/src/session/skill.ts`)

- `session_skill::get` ports the adapter callback flow: await plugin activation, resolve the session's `Skill.Service`, look up the skill, return `Session.SkillNotFoundError` naming the requested ID when absent, and otherwise copy the skill with `instructions(skill.id)` replacing `content`. Because the upstream `Skill.LoadError` schema/runtime is not yet ported, an instructions failure is carried as the upstream error message string in the result variant; `Instance` location context and plugin activation runtime wiring are pending. `session-skill.test.ts` remains TODO.

## Location binding (`packages/core/src/location.ts`)

- `location_binding::bind(ref, services)` ports the Location layer body with injected `EnvironmentHost.available`, `FSUtil.isDir`, and `Project.resolve(directory, { persist, local })`: local is true only without a workspace ID on an available host, persist is true for workspace locations or when the local directory exists, and the result carries the resolved project ref plus optional `Project.Vcs`. Upstream's `makeLocationNode`/`LayerNode` dependency graph and project/fs services are runtime wiring not yet ported, so `location.test.ts` remains TODO; focused tests cover both upstream scenarios and the local persist matrix.

## Session synthetic (`packages/core/src/session/synthetic.ts`)

- `session_synthetic::make(input, services)` ports the session synthetic admission flow with injected synchronous `get`/`admit`/`poke` callbacks: it requires an existing session (`Session.NotFoundError`), defaults the message ID via `SessionMessage.createID()` and delivery to `steer`, admits a `synthetic` inbox item with `wake: true` unless `resume` is explicitly false, maps `SessionInbox.LifecycleConflict` (or a mismatched admitted item) to `Session.SyntheticConflictError {sessionID, inputID}`, and pokes only when resuming a session without a staged `revert`. Upstream `session-prompt.test.ts` exercises this through the full Session/Store/Inbox runtime, which remains TODO; focused tests cover the admission defaults, resume/revert gating, missing-session, conflict and mismatch paths.

## Plugin permission AssertInput (`packages/plugin/src/permission.ts`)

- `plugin_permission::AssertInput` and `Codec<AssertInput>` port the Effect `Schema.Struct` fields (`sessionID`, optional `agent`, `action`, `resources`, optional `save`, optional `metadata`, optional `source`) over the existing `Permission.Source` codec; encoding omits absent optionals like Effect's optional transform, and `sessionID` is validated with the `ses_` id rule. The promise adapter's `decodeUnknownEffect` call and permission domain runtime remain TODO; focused tests cover full/minimal round-trips and malformed-field errors.

## Session stop tree (`packages/core/src/session/stop-tree.ts`)

- `session_stop_tree::make(sessions, jobs)` ports the cancellation tree as synchronous callbacks over injected Session/Job services: `cancelPendingInbox` swallows inbox failures and ignores cancel failures per item; `stopTree` marks the session stopping, loops until inbox/active/new-child checks settle, marks known children, cancels jobs quietly before and after interrupt/wait (swallowing `Session.NotFoundError`), recursively stops children, and unmarks known children/session through RAII guards. `CodeModeAgents.markStopping`/`unmarkStopping` use the existing process-local registry. The Effect service implementations and runtime tests in `subagent-report.test.ts`/`tool-cancel.test.ts` remain TODO; focused tests exercise the loop, new-child recheck, error swallowing and direct inbox cancellation.

## Plugin contract types (`packages/plugin/src/{app,options,storage,worktree}.ts`)

- `schema/plugin_contracts.hpp` maps the type-only plugin-facing records: `App{name,version,channel}`, `PluginOptions` as a string-keyed JSON record, storage `StorageEntry`/`StorageScanOptions`/`StorageScanResult` with `limit` kept as `double` for JavaScript number semantics, and worktree create/remove/result/entry records with a `WorktreeEntryType` enum replacing the `"root" | "worktree"` literal union. The promise/effect adapter and domain runtime implementations remain TODO; no upstream test file targets these standalone type declarations.

## VCS patch helpers (`packages/core/src/vcs/patch.ts`)

- `schema/vcs_patch.{hpp,cpp}` ports the constants, `Patch`, `emptyPatch`/`addPatch`/`deletePatch` via the existing jsdiff-compatible `tool_file_diff::structuredPatch`/`formatPatch` now parameterized by context lines (0 for these builders, 4 default for `fileDiff`), `countPatch` header filtering, `parseQuotedPath`/`parsePathToken`, `fileFromDiffPath`/`fileFromGitHeader`/`fileFromPatchChunk`, `splitGitPatch` (dropping the trailing chunk when truncated), and `chunksByFile`. `FileChunks` preserves JavaScript Map insertion order with `entries`, `get` (optional) and `contains`. Git/VCS caller runtime and the patch-related assertions inside `git.test.ts` remain TODO; focused tests cover the pure helpers.

## Provider gateway plugin (`packages/core/src/plugin/provider/gateway.ts`)

- `schema/plugin_provider_gateway.{hpp,cpp}` ports `fingerprint`, `catalogModel`, and `chatAuth`. `fingerprint` delegates to the existing shared-cache SHA-256 prefix helper. `catalogModel` keeps the upstream aliases (`bedrock`, `fireworks`, `gemini`, `opencode-zen`, `vertex`), maker list, `@slug/` no-catalog rule, self exclusion, full-ID-before-bare candidate order, and enabled-model filter, but visits all catalogs per candidate (the upstream `Effect` fold does the same).
- `chatAuth` accepts injectable Identity and active-credential services. A named identity calls `identity::requestHeaders` with the fetched token and filled headers, sends `secret = "identity:<id>"`, never consults credentials, and propagates token/header errors. Otherwise an active `Key`/`OAuth` credential supplies the bearer token (`OAuth` uses `"sign-in"` as its secret), `External` or no credential falls back to `apiKey`, and header-callback failures propagate. Effect the plugin's provider editing hooks and model-catalog service wiring remain runtime TODO; focused tests cover the helper.

## Fireworks provider (`packages/ai/src/providers/fireworks.ts`, `fireworks/embeddings.ts`)

- `ai/providers/fireworks.{hpp,cpp}` ports the native Fireworks Chat Completions host (OpenAI Chat protocol with cache affinity enabled) and the OpenAI Embeddings API on the shared `https://api.fireworks.ai/inference/v1` base URL with `FIREWORKS_API_KEY` auth. `embeddingsModel` selects the named `openai-embeddings` API like the package entrypoint. Custom `baseURL`, headers, body and provider native options flow through the existing provider settings builder. Focused tests cover the declaration and models; the full `native-providers.test.ts` and `media-entrypoints.test.ts` suites remain TODO pending the other provider entrypoints.

## Cloudflare shared provider helpers (`packages/ai/src/providers/cloudflare-shared.ts`)

- `ai/providers/cloudflare_shared.{hpp,cpp}` ports `accountId`, `baseURL`, `runBaseURL`, the gateway/workers auth environment variable lists, `workersAICompatibility` and `gatewayCompatibility`. Missing account/base URLs return the upstream `ProviderConfiguration` AI error messages; `accountId` is percent-encoded like JavaScript `encodeURIComponent`; `runBaseURL` trims trailing slashes and requires `/ai/v1` before replacing it with `/ai/run`. Focused tests cover success/error paths and compatibility selection; the full `provider/cloudflare.test.ts` suite remains TODO pending the Cloudflare protocols and gateway provider ports.

## OpenRouter provider plugin helpers (`packages/core/src/plugin/provider/openrouter.ts`)

- `schema/provider_openrouter.{hpp,cpp}` ports the helper surface: `resolveBaseURL` (trim/default/trailing-slash/`http(s)` scheme validation), `configKey` and `modelsKey` cache keys (connection access or `settings`, SharedCache key fingerprint), the `/models/user?output_modalities=all` GET request with accept/bearer/referer/user-agent headers, tolerant `{data:[{id}]}` decoding (malformed entries skipped, duplicates collapsed in first-seen order), legacy referer header injection for providers whose package is `@opencode/ai/providers/openrouter`, and allowed-model filtering using `modelID ?? id`. Focused tests cover these helpers; the plugin host, SharedCache service, HTTP execution, config-updated subscription and `provider-openrouter.test.ts` remain TODO.

## Session interrupt tool helpers (`packages/core/src/tool/plugin/session-interrupt.ts`)

- `schema/tool_session_interrupt.{hpp,cpp}` ports the tool metadata (`opencode.tool.session-interrupt`, name `interrupt`, namespace `opencode.session`, codemode), description, JSON input schema (`sessionID` string with description), `Input` codec (validates the `ses` prefix), caller/ancestor chain guard, and the recursive stop order (`cancelSession`, `interrupt`, `cancelSession`, then `list(parentID, 1000)` and child recursion). Session/Job services are injected callbacks; a failed target or ancestor lookup becomes a `Tool.Error` with message `Unable to interrupt session <target>` and the encoded `Session.NotFoundError` in `error`, while the self/ancestor refusal stays a bare `ToolFailure`. The plugin host registration, `Tool.Service` wiring, and `plugin/internal-flag.test.ts` registration coverage remain TODO.

## Claude Agent integration helpers (`packages/core/src/plugin/provider/claude-agent/integration.ts`)

- `ai/claude_agent/integration.{hpp,cpp}` ports `METHOD_ID`, the integration/method metadata (`Claude Agent`, external `claude-login`), and `problem(State)` over the ported probe helpers: missing reports `needs_auth` with the setup URL, failed uses the probe message without URL, and ready reports the login hint only when `probe::isLoggedIn` is false. The Windows login hint is selected by an explicit `windows` flag instead of reading `process.platform`; callers on Linux use the default. Integration editor transforms, the status change stream, and `ProviderRefresh.onSwitch` wiring remain TODO.

## Provider entrypoint wrappers (`packages/ai/src/providers/openai/{chat,embeddings}.ts`, `packages/ai/src/providers/openai-compatible/embeddings.ts`)

- Added `openai::chatModel`/`openai::embeddingsModel` and `openai_compatible::embeddingsModel` over `provider::entrypoint`, mirroring the Cohere precedent. Because the port has no media/speech/transcription/Responses protocols for OpenAI yet, only the named APIs whose protocols are ported (`chat-completions`, `openai-embeddings`) have entrypoint helpers; the remaining OpenAI and OpenAI-compatible wrapper rows stay TODO until those protocols exist. OpenAI settings normalization (`organization`, `project`, `queryParams`) is shared with `openai::model`; focused tests in `tests/ai/provider_entrypoints_test.cpp`.

## Claude Agent tool server bridge (`packages/core/src/plugin/provider/claude-agent/tools/server.ts`)

- `ai/claude_agent/tools/server.{hpp,cpp}` ports the bridge behavior over the ported names/pending helpers: MCP server info (`opencode`, `1.0.0`) and `tools` capability, `tools/list` definitions with `ToolNames.short`, `readOnlyHint: false`, `anthropic/alwaysLoad: true` and `anthropic/maxResultSizeChars: 500000`, and the `tools/call` handler that prefixes the requested name, rejects unregistered tools with the upstream message, and awaits `Pending::call`. The upstream dynamic import and construction of the `@modelcontextprotocol/server` `Server` instance (and returning the SDK config envelope) are not ported because that MCP SDK server runtime does not exist in the port; callers bind `list` and `call` to their server transport. Focused tests in `tests/ai/claude_agent_tool_server_test.cpp`.

## Server schema-error and defect-response middleware helpers

- `src/server/middleware/schema_error.{hpp,cpp}` ports the pure transform over `Input`/`EndpointContext`: UTF-16 code-unit `REASON_LIMIT` truncation, Body/ResponseHeaders encoding failures returning an `UnknownError` with an injectable `err_` ref and error log annotations, and request decoding failures returning `InvalidRequestError` with warning log annotations. `ref` generation is injectable (default `err_` + first 8 hex chars of `util::uuid()`); Effect's HttpApiMiddleware response/log wiring is not ported.
- `src/server/middleware/defect_response.{hpp,cpp}` ports empty-500 replacement, `StorageFailure.message` fallback, `UnknownError` body and redacted route annotations. `redactUrl` mirrors `UrlParams.redactUrl` over the server's `redactedUrlParams()`: userinfo becomes `REDACTED:REDACTED`, matching decoded query names get value `REDACTED`, and other text is preserved. The logged cause is summarized as `{"storage": message|null}` rather than Effect's serialized Cause, because `database_error::Cause` has no JSON codec; the live `defect-response.test.ts` cases await the server runtime. Focused tests are in `tests/server/{schema_error,defect_response}_test.cpp`.

## Plugin effect and promise domain type contracts

- `src/schema/plugin_domains.hpp` holds the payload and record contracts shared by the conditionally separate `effect/` and `promise/` modules: integration methods/OAuth payloads, permission evaluation, push send/notification, provider record, local/git reference sources, artifact publish records, command invocation, AI SDK hook payloads, shell create-before, VCS scope/branch inputs, session request/context/title/compaction/retry/idle/hook payloads, RPC error factory/call context and the identified-tool wrapper. `Message` from packages/plugin/src/message.ts is represented as an `ai::schema::Message` plus optional metadata because the `providerMetadata`/`native` rename is a TypeScript conditional mapped type over the AI message union.
- `src/schema/plugin_effect.hpp` and `src/schema/plugin_promise.hpp` map the type-only domain files. `Effect.Effect<A, E>` and `Promise<A>` both map to `asio::awaitable<lazycode::Result<A, E>>` (promise callbacks return that awaitable rather than a JavaScript Promise); `AbortSignal` maps to `std::stop_token` (`PromiseContext` or RPC call context). `Effect.Stream` and `AsyncIterable` both map to `util::Stream<Json, Json>`. Hook specs are represented as payload structs plus a payload variant for the named-hook registration function; type-level `ToolFailures` survives as the `ToolFailures` mapping struct, with hook callback failure payloads erased to `Json` except `PermissionDomain::assert` which keeps `tool::Error`.
- The inherited `*Api` methods (AgentApi, ProviderApi, SessionApi, etc.) are not repeated on each domain struct; those client surfaces belong to the client layer, while the plugin-specific `transform`/`reload`/`hook`/`register`/`connection` members are declared here. `Location.Info` and the plugin `Context` composition live with the downstream `index.ts` re-exports. The runtime `effect/plugin.ts`, `promise/plugin.ts` and `promise/adapter.ts` rows remain TODO. Focused compile/shape tests are in `tests/schema/plugin_domains_test.cpp`; no upstream test file targets these type-only declarations.

## Azure provider entrypoint wrappers (`packages/ai/src/providers/azure/{chat,embeddings,messages}.ts`)

- Added `azure::chatModel`, `azure::embeddingsModel` and `azure::messagesModel` over `provider::entrypoint`, selecting the named APIs `chat-completions`, `openai-embeddings` and `messages` served by the existing Azure provider build. The remaining Azure wrapper rows (`decisions.ts`, `images.ts`, `responses.ts`) and the `azure.ts` source row stay TODO until the OpenAI Decisions/Images/Responses protocols and provider host rules are ported. Focused coverage is in `tests/ai/provider_entrypoints_test.cpp`.

## Session cwd instructions (`packages/core/src/session/cwd-instructions.ts`)

- `src/schema/session_cwd_instructions.{hpp,cpp}` ports the pure pieces of `SessionCwdInstructions`: the `core/cwd-instructions` key and removal text, `filenames`, `InstructionDiscovery.render`, the `File | File[]` codec and instruction source closing, effective-cwd fallback for non-local Locations, coverage-by-discovery, skip rules, stop directory and read/availability outcome folds. Because the port's `SessionCwd.Resolved` stores only the environment ID, environment availability is passed explicitly to `shouldSkip` and the non-Ready outcome is a separate `nonReadyResult` helper. The Effect service layer, Database `InstructionStateTable` lookup, `Environments.availability`, `SessionInstructions.discoverUp`, Bus synthetic publishing and the runtime `session-cwd-instructions.test.ts` cases remain TODO. Focused tests are in `tests/schema/session_cwd_instructions_test.cpp`.

## Remote access (`packages/server/src/remote-access.ts`)

- `src/server/remote_access.{hpp,cpp}` ports the pure pieces of `RemoteAccess`: `remotePeer` treats missing, `127.*`, `::1` and `::ffff:127.*` addresses as local and all other peers as remote; `deniedMessage` reads the last matching (earliest-loaded) `experimental.server.pair` statement on resource `*` and formats `${message}: remote access is turned off` for a deny. The overloads accept either `config::Entry` documents or the managed-policy `Document` adapter for organization-owned policies. The Effect service `make`, `HttpRouter.middleware` wiring with `ServerAuth`/`pairedRequest`, `ServerProcess.remoteAccessDenied`, and the live `remote-access.test.ts` cases remain TODO. Focused pure tests are in `tests/server/remote_access_test.cpp`.

## Simulation protocol barrel (`packages/simulation/src/protocol/index.ts`)

- This module only re-exports `@opencode/protocol/simulation` (core RPC/namespace types plus `Terminal` and `Image`). All exported names are already ported in `src/protocol/simulation.hpp`, `src/protocol/simulation/terminal.hpp` and `src/protocol/simulation/image.hpp`, so no additional code is required. The corresponding protocol test row is DONE with all 17 literal upstream cases.

## SDK and client contract barrels (`packages/client/src/contract.ts`, `packages/sdk/src/{contracts,tool,effect/tool}.ts`)

- These modules are type-only/re-export barrels, mapped to compiling C++ headers: `src/client/contract.hpp` forwards to `protocol/client.hpp`; `src/sdk/contracts.hpp` includes every corresponding schema header (with `schema::schema` supplying `AbsolutePath`/`RelativePath`); `src/sdk/tool.hpp` maps the Promise SDK tool exports to `schema/tool.hpp` plus `schema/plugin_promise.hpp` (`ToolContext`, `Info`); `src/sdk/effect/tool.hpp` maps the Effect exports to `schema/tool.hpp` plus `schema/tool_runtime.hpp` (`Context`, `Info`). `tests/sdk/contracts_test.cpp` compiles the headers and checks representative mapped types/helpers.
- Including the schema barrel exposed an include-order ambiguity in `schema/tool_runtime.hpp`: once `schema/helpers.hpp` defined `lazycode::schema::schema`, unqualified `schema::decode`/`encode` inside `lazycode::schema::tool` resolved to the nested namespace. The `ValueSchema::of` calls are now fully qualified to `::lazycode::schema::*`.

## Code Mode path (`packages/core/src/codemode/path.ts`)

- `src/util/codemode_path.{hpp,cpp}` ports the pure flavor logic: `workingContext` chooses the session cwd first, then a Location directory using its environment rules or host rules, and otherwise returns the `Code Mode path needs a Location.` error; `flavor` builds the host context or fixed POSIX/Win32 root flavors; `resolve` folds multi-part paths with absolute resets; `relative` resolves both arguments against the flavor directory before relativizing. It reuses `util::media::PathFlavor` (host rules default to POSIX on the Linux target). The Effect `Extension` with sandbox globals (`path`, `path.posix`, `path.win32`) and the runtime `machine-paths.test.ts` cases remain TODO. Focused pure tests are in `tests/util/codemode_path_test.cpp`.

## Config discovery helpers (`packages/core/src/config/discovery.ts`)

- `src/util/config_discovery.{hpp,cpp}` ports the pure platform/helper surface: `systemDirectory` (default platform `linux` for the C++ target, explicit `darwin`/`win32` supported; Windows root comes from Node `path.win32.parse(...).root` then Win32 join), `preferencePaths` (single-segment user validation), `registryKey`, and `stripPreferenceMetadata` (ordered JSON object filtering so non-metadata key order is kept; non-object JSON is returned byte-for-byte and malformed JSON throws).
- `Sources` and `names` now live in `util::config_discovery`; `util::config_watch` aliases them instead of duplicating the mirror.
- The `discover`/`overlay` Effect services and `tests/core/config/discovery.test.ts` runtime cases remain TODO.

## Config integration helpers (`packages/core/src/config/integration.ts`)

- `src/schema/config/integration.{hpp,cpp}` ports `decodeRemote` / `Codec<Remote>`, `make`, `result`, `suppliers`, and the `Document` / `WellKnownDocument` codecs. Remote decoding applies the allow-list, lenient per-field fallbacks, unknown policy action/effect filtering with legacy policy normalization, and per-agent field/rule dropping; `make` strips provider/model/variant credential keys (`apiKey`, `authToken`, `accessToken`) and provider `env`, removes agent `request`, `allow` rules and non-own models, keeps only remote MCP servers (dropping the MCP timeout like the upstream `new ConfigMCP.Info({ servers })`), and copies policies/websearch.
- `suppliers` consumes an entry variant (`config::Document`, `config::Directory`, integration `Document`, `WellKnownDocument`) and lets the last well-known document define each provider. `IntegrationResult` is a variant of `Applied`/`Withheld`/`Cleared`; `result` returns only `Applied` or `Withheld`, preserving document metadata and reducing withheld info to policies.
- The Config service loading/overlay/effective-document runtime and the live `config.test.ts`/`policy.test.ts` integration cases remain TODO; focused tests cover six literal upstream cases plus two helper cases in `tests/schema/config_integration_test.cpp`.

## Config agent plugin (`packages/core/src/config/plugin/agent.ts`)

- `src/schema/config_agent_plugin.{hpp,cpp}` ports the plugin's pure legacy source table, source directories, native-field detection, home-relative path-action permission expansion, legacy markdown discovery, and per-file markdown decode. `discover` accepts an injectable scan callback and otherwise uses the filesystem glob scanner with the ignored directories, absolute results and symlink following; a scan failure yields no files like the upstream fallback, and each source's files are sorted before concatenation in legacy-source order.
- `decode` skips empty content, malformed markdown and decode failures; an unsupported key with no native key is treated as a legacy V1 document and migrated, while a file using a native key is decoded as V2 with the body as `system`, unknown fields ignored and accent colors dropped. The derived name comes from frontmatter `name` or the file path relative to the config directory with source-directory prefix and `.md` removed. Media tool permission names are renamed, and mode sources force primary mode.
- The Effect plugin runtime (directory scan/reload, `observeSources`, config-service registration and agent editor transform) and the live reload/dynamic cases in `tests/config/agent.test.ts` remain TODO; focused tests cover the literal pure cases.

## Config command plugin (`packages/core/src/config/plugin/command.ts`)

- `src/schema/config_command_plugin.{hpp,cpp}` ports the plugin's pure markdown decode, directory scan/load, and template evaluation. Decode parses frontmatter, joins a legacy separate variant, trims the body into `template`, drops malformed markdown and decode failures, and derives the command name from the relative path with the `command/` or `commands/` prefix and `.md` suffix removed. Directory loading uses the `{command,commands}/**/*.md` scan, sorts files, skips unreadable/invalid files and supports injectable scan/read callbacks for tests.
- `evaluateTemplate` mirrors positional `$N`/`$ARGUMENTS` replacement (including literal `$` replacement input, apostrophes, and last-positional remainder), the append-input when no placeholder exists, trimming, and shell interpolation. Shell interpolation accepts an injectable runner instead of the Effect `AppProcess`/`ShellSelect` services and runs matched sources in order (the upstream service runs them with concurrency two while preserving order); failures are wrapped with the same `Shell interpolation failed for "<source>": <message>` text.
- The Effect plugin transform, config-entry observer/reload/debounce wiring, command execution, agent/model switching and session/subagent spawning remain TODO, along with the live runtime cases in `tests/config/command.test.ts`; focused tests cover the pure markdown, directory, interpolation and shell-helper cases.

## Skill core and discovery helpers (`packages/core/src/skill.ts`, `packages/core/src/skill/discovery.ts`)

- `src/schema/skill_core.{hpp,cpp}` ports the pure core skill helpers: URI construction/checks, disk/virtual location, safe file paths, `parseFilePath`/`parseAddress` with canonical trailing-slash stripping, `toModelOutput` including JS-style content trimming, and `prepare` for virtual files (sorted, manifest excluded, first ten) or disk SKILL.md folders (injectable or default absolute/dot/ignored-directory file scan). The default scanner follows the filesystem glob service; the Effect `Skill.Service` state/editor, lazy content/file loading, resolver/read/approval/instructions runtime, policy integration and bus updates remain TODO.
- `src/schema/skill_discovery.{hpp,cpp}` ports `isSafeSegment` and `isSafeRelativePath`, including UTF-8 percent decoding validation, scheme/`URL.canParse`-style rejection, POSIX and Win32 absolute checks, and NUL/separator/query/fragment rejection. The Effect discovery service's HTTP index fetch, retries, cache hashing, parallel download, version check and staging/rename swap remain TODO.
- The literal `parseAddress` and `parseFilePath` cases from `tests/skill.test.ts` are mirrored as focused Catch2 cases; the remaining Skill Service runtime cases, `skill-discovery.test.ts` pull cases and server/plugin skill wiring remain TODO.

## Config skill plugin (`packages/core/src/config/plugin/skill.ts`)

- `src/schema/config_skill_plugin.{hpp,cpp}` ports the plugin's pure helpers. `resolve` maps config directory entries to `skill`/`skills` subdirectories and document `skills` entries to deduped HTTP(S) URL or directory sources, expanding `~/` against home and joining relative paths under the location directory. As upstream, only `http:`/`https:` URLs become URL sources; other URL-like strings follow the filesystem path branch, and duplicate sources are removed with `skill::equals`. `firstMissing` walks POSIX parent directories until it finds an existing parent and returns the first missing component. `compatibilityDirectories` and `isCompatibilitySource` mirror the `.claude`/`.agents` roots and directory-name checks.
- `load` accepts injectable pull, scan and read callbacks (defaulting to the filesystem skill scanner and safe reader). A URL pull returning no directories, returning nothing or throwing marks the load incomplete and yields no skills from that source; unreadable/empty files and skipped markdown are ignored. `loadAll` merges sources in order with later-source precedence for duplicate skill ids while keeping first-seen ordering, and ANDs completeness.
- The Effect watcher pipeline (`sourceWatches`, `watchDirectory` realpath/symlink/missing-parent watches, `sources.sync`/rescan debounce), config-change subscriptions, SkillDiscovery pull caching, and Skill editor transform/reload wiring remain TODO, along with the live runtime cases in `tests/config/skill.test.ts`; focused tests cover the pure helpers and loader cases.

## Config source plugin (`packages/core/src/config/plugin/source.ts`)

- `src/schema/config_source_plugin.{hpp,cpp}` ports the pure plugin-source helpers: add/remove spec parsing (including the lone-dash error), configured target resolution for `file://` URLs and `./`/`../` relatives, absolute local-file rejection with an injectable file check, directory-entry discovery via `plugin_source_directory`, and nested git worktree shadowing. Shadowing resolves project paths through an injectable/default canonical resolver and drops canonical `.opencode` entries when the active worktree provides the same relative plugin path.
- The Effect scan pipeline (entrypoint resolution via Host, existence/directory checks, package.json/entrypoint mtime stats, GUI-only entrypoints), configured-source watcher subscriptions, change stream and supervisor runtime remain TODO; focused tests cover the pure helpers.

## Config instruction plugin (`packages/core/src/config/plugin/instruction.ts`)

- `src/schema/config_instruction_plugin.{hpp,cpp}` ports the plugin's pure helpers: HTTP(S) source detection via `util::Url::parse`, missing/denied platform-error classification (including `ENOTDIR`/`EISDIR`), bounded host-file reads capped at `SessionInstructions.MAX_BYTES` with injectable stat/read hooks, configured instruction pattern matching (`~/` expansion, literal-parent absolute scans, project `globUp`, global-config scans and scan-failure fallback), and unique configured source collection across document entries in first-seen order.
- The Effect plugin runtime (discovery scope activation, global/project/configured source loading, watcher subscriptions and debounce, remote URL fetch with timeout/last-good cache and concurrency, config-update reconfigure and discovery transform/reload) remains TODO; focused tests cover the pure helpers.

## Config observers (`packages/core/src/config/plugin/observers.ts`)

- `src/schema/config_observers.{hpp,cpp}` ports the plugins' pure configuration transforms over `config::integration::Entry` values: `image`/`compaction` keep non-integration documents and only the last integration document that sets the key, then map each configured entry to a configure call (preserving empty calls); `toolOutput`, `snapshot`, `shell` and `websearch` take the latest defined value across document-like entries; `locationWatcher` collects every configured ignore list in order; `worktree` expands `~/` under home and resolves other paths against the project's canonical checkout. As upstream, an explicitly empty shell string is falsy and applies nothing (yielding no configure call rather than falling back to an earlier shell).
- The Effect plugin wrapper (`ConfigEntryObserver.observe`, per-domain reload subscriptions, editor apply wiring, and live reload tests in `image.test.ts`, `compaction.test.ts`, `tool-output.test.ts`, `snapshot.test.ts`, `shell.test.ts`, `websearch.test.ts`, `worktree.test.ts`) remains TODO.

## Variant resolver (`packages/core/src/variant.ts`)

- `src/ai/variant.{hpp,cpp}` ports the pure resolver into `lazycode::ai::variant`: `Support` maps the toggle/effort/budget_tokens reasoning shapes; `supports(Reasoning)` drops the upstream `"default"` effort sentinel and omits empty effort/budget lists; `resolve` and the overload taking explicit support lists implement the protocol-specific spellings and ordering, and `persistent()` produces the encrypted-responses `"persistent"` variant.
- Protocol selection follows upstream precedence using package overrides, metadata `provider:api` entries, shared API protocol mappings and the AI SDK provider table (including SAP AI Core and `gitlab-ai-provider` spellings). It lives in `lazycode_ai` because it depends on `provider_package_metadata` and `aisdk_native`; `lazycode_schema` cannot depend on `lazycode_ai`.
- `tests/ai/variant_test.cpp` mirrors all 18 upstream test blocks and loops the `test.each` SAP package values in one Catch2 case (19 cases, 83 assertions); JSON equality is order-insensitive under `nlohmann::json`, matching the upstream object comparisons.

## Config provider plugin (`packages/core/src/config/plugin/provider.ts`)

- `src/ai/config_provider_plugin.{hpp,cpp}` ports the pure `configuredProviders`, `applyIntegrations`, `applyProviders`, `applyModels`, `integrate`, `overlayProvider` and model overlay helpers. The Effect plugin definition, `ConfigEntryObserver` subscriptions, reload/Bus wiring and the live runtime cases in `tests/config/provider.test.ts` remain TODO; the focused harness emulates provider/model/integration editors in memory.
- Provider package values are read from `provider::Info`; an empty package is treated as unset when resolving model variants, matching the upstream `??` fallback. Model overlay preserves the upstream distinction between `applyModels` (inherit object only when a base model exists) and `integrate` (always passes an inherit object so provider package/baseURL clearing still runs).
- Provider and model identifiers forced by editors (`id`, `providerID`, integration id) are restored by the test harness; the helper does not perform `AISDKNative.rewrite` package normalization on its own, mirroring the upstream callbacks.
- Map-backed model/provider/config collections iterate in sorted key order in C++ rather than JavaScript insertion order; object equality comparisons remain order-insensitive through `Json`.

## Config normalizer (`packages/core/src/config/normalize.ts`)

- `src/schema/config_normalize.{hpp,cpp}` ports `ConfigNormalize.normalize` with the canonical decode-then-encode pipeline, V1 legacy migration, native precedence, named-map merge, permission source-order preservation and non-leaking diagnostics. `OrderedJson` is used internally and for output so insertion order in the upstream literal tests is preserved; when the public `Json` (sorted keys) overload is used as input, object key order follows `nlohmann::json` sorting rather than JavaScript insertion order. Deep comparisons in tests use `Json` so this ordering difference does not affect equality.
- `normalize(const Json&)` and `normalize(const OrderedJson&)` share the same pipeline; only map iteration/encoding order can differ for unordered inputs.
- The upstream Effect Schema `Arbitrary` property check (100 randomized `Config.Info` round-trips) is represented by a fixed JSON-round-trip case, so the `packages/core/test/config/normalization.test.ts` ledger row stays TODO. All 44 literal upstream `test(...)` names and the four `test.each` groups (consolidated into eight extra Catch2 cases) are ported and pass in `tests/schema/config_normalize_test.cpp`.
- `ObjectDecoder` now rejects non-object JSON rather than treating scalars as empty structs; this is stricter and aligns with the upstream `Schema.Struct` behavior, and required the warming/experimental scalar-input handling in `src/schema/config/warming.cpp` and `src/schema/config/experimental.cpp` to encode canonical duration strings and reject scalar video/image values as normalization expects.

## Simulation recording

`recording::Timeline` replaces the Node `Writable`/`WriteStream` pipeline with
synchronous `std::ofstream` writes and an injectable millisecond clock. Writes are
serialized immediately instead of being buffered by the stream, so the traced
per-chunk timestamps are captured at the `write` call; `finish()` remains
idempotent and returns the same path or first stream failure. The sidecar failure
path is exercised by a directory at the sidecar path; the symmetric output-stream
failure is tracked through the same failure field but is not injectable for tests.
JSONL key order matches upstream through `nlohmann::ordered_json`, and integral
timestamps/dimensions serialize as integers rather than floating point numbers.

## Machine frames

`machine::frames::read`, `write`, and `rekeying` expose the pure framing and
rekey-counting logic over injectable carriers and ciphers. `open()` (outbox
prioritization, scoped writer fiber, stream teardown) is not ported here and
awaits the link runtime. Carrier/cipher failures are returned as error strings;
`write` folds any carrier or encrypt failure into `"SendFailed"` because the
upstream effect already terminates the link on the first failed send.

## KV and leader lease

`kv` exposes the upstream KV operations over an injectable row backend instead
of Drizzle/SQLite. Stored values are raw JSON text so damaged rows are preserved
verbatim; parse failures behave like SQLite `json_valid` filtering on read and
scan. `set`, `remove`, and lease operations take explicit timestamps instead of
reading the wall clock. `LeaderLease` uses read-then-write on the injected
backend (the helper is single-threaded); a damaged lease row cannot be claimed
and returns `false`, whereas the upstream `json_extract` error would terminate
the effect. `packages/core/src/kv/sql.ts` and the global service node remain
unported with the SQLite runtime.

## Database table descriptors

The Drizzle `sqliteTable` declarations are represented as portable metadata
descriptors in `schema::database` (31 tables plus the shared timestamp columns).
Column modes, defaults, cascade/set-null references, composite primary keys and
index WHERE clauses are preserved; SQL expressions that reference row values at
runtime remain query strings. The SQLite/Drizzle execution layer and
`project/sql.ts` helpers (`visibleProject`, `upsertProject`) are not ported here.

## Workspace provider and legacy driver contracts

`WorkspaceProvider` and `WorkspaceDriver` are callback-based contracts over
`Result` rather than Effect services. `HostIdentity` exposes only `publicKey`
and `sign`; provider definitions and exact-own-key registries preserve upstream
lookup semantics (missing, inherited `constructor`/`toString` and `__proto__`
names fail with `ProviderNotFound`). `WorkspaceDriver.toProvider` passes a
restricted identity to legacy callbacks whose `seed()` fails with
`Identity.InvalidKey { file: "workspace", reason: "seed is not exposed to
workspace drivers" }`. The connected driver handle is a virtual `Driver` with
static `DriverOptions`; Effect `RegistryService`/node construction and the
environment runtime remain outside this contract unit.

## Models.dev v1 catalog conversion

`models_dev_v1` ports the pure `isV1` and `toV2` catalog conversion with JSON
objects represented by sorted `Json` maps rather than JavaScript insertion
order. Optional v1 fields are validated strictly, and providers or models that
fail schema decoding are skipped while v2 and mixed catalog entries are kept.
The bundled snapshot loader and the models-dev service/refresh runtime remain
outside this helper.

## Worktree strategies

`worktree_strategies` ports the default state directory calculation, initial git
strategy map/selection, and the `configure`/`add` editor as a synchronous
`State` helper over `Result` callbacks. The service-facing `directory` is
passed separately from the editable state directory, matching upstream's
`location.directory` versus `global.data` distinction. The Effect `Service`,
`makeLocationNode` dependency graph and Git/Location/Global runtime wiring
remain outside this helper unit.

## Project SQL helper

`project_sql` adds the `project` and `project_directory` table descriptors and
models the project query behavior without a SQLite/Drizzle execution layer.
`visibleProject` is represented as an ASCII case-insensitive `scratch-` prefix
predicate matching SQLite's default `LIKE` behavior, and `upsertProject`
models the insert-on-conflict contract over project rows: a new row stores the
canonical worktree and empty sandboxes, while a conflict only updates the VCS
column when the provided value differs or clears an existing value. Wiring
these statements to the database runtime remains outside this helper.

## Plugin source package target resolution

`plugin_source_package` ports `missingPackageTarget` for POSIX path semantics
and accepts an optional injected `exists` predicate; when omitted it checks the
real filesystem. Package-internal `#` imports return nothing, scoped and
unscoped specifiers reduce to their package name, and the search walks from the
importer directory to the nearest `package.json`, falling back to the importer
directory when none exists. The node/bun source loaders that call this helper
remain outside the unit.

## Filesystem FFF binding

`filesystem_fff` models the upstream `fff.ts` result union as `Result<T,
string>` and the picker/backend callbacks as virtual C++ interfaces. `bind`
delegates availability and creation to an optional shared backend, preserving
the upstream behavior that a present backend's `create` is called even when it
reports unavailable; a missing backend returns the configured unavailable
message. The workerd adapter binds no backend with the upstream message. The
native Node and Bun backends that load the external fff modules remain outside
this contract unit.

## Client generated errors

`client_error` combines the generated Promise `ClientError` and Effect
`ClientError` contracts in one helper. The Promise error keeps the upstream
reason literals and message composition: an explicit non-null detail wins over
an Error cause message, an empty detail renders the reason alone, and any
other detail renders `"<reason>: <detail>"`. `Options::detail` uses
`std::nullopt` for upstream undefined and null, and `Cause` pairs an opaque
JSON value with an optional Error message so cause detection stays explicit in
C++. The Effect tagged error encodes `_tag: "ClientError"` and keeps
`Schema.Defect()` as an opaque JSON `cause` value, matching the port's other
Defect boundaries; generated client runtime wiring remains outside this unit.

## Persistent PTY binary resolution

`persistent_pty_binary` ports the Node, Bun and workerd binary resolvers.
`Asset` is a variant of absent, path string and embedded descriptor, modeling
the build-time `pty-binding.ts` contract while the compiled binding value stays
outside the unit. Node and Bun read `OPENCODE_PTY_BIN` through an injectable
environment override, with empty values falling through like upstream's `||`.
Bun's embedded descriptor delegates to the already-ported private executable
installer under `<bin>/opencode-pty`; when no reader callback is supplied it
reads the descriptor path from disk. Workerd throws the upstream unavailable
message. Daemon/index callers and platform process spawning remain TODO.

## Server location helpers

`server/location` ports the synchronous pieces of `packages/server/src/location.ts`.
`locationError` maps `FileSystem.DirectoryNotFoundError` fields to
`LocationNotFoundError`; `response` wraps data with the resolved
`schema::location::Info`; `sessionInfo` validates the raw session ID as a JSON
value, reports `InvalidRequestError` with field `sessionID`, and maps an absent
lookup to `SessionNotFoundError` through the existing `missingSession` helper.
`requestRef` resolves `location[directory]` from the request URL (absolute or
relative to `http://localhost`), otherwise a non-empty lowercase
`x-opencode-directory` header decoded with `decodeURIComponent` semantics and
raw fallback on malformed escapes or invalid UTF-8, otherwise the fallback
directory (defaulting to `std::filesystem::current_path()`). The `LocationServiceMap`
and `LocationMiddleware` HTTP layer wiring remains pending.

## Declarative database migrations

`database_migrations` holds the 72 declarative SQL migration descriptors from
`packages/core/src/database/migration/` in generated application order, keeping
each id, `foreignKeys` flag and literal statement text. The 8 imperative
migrations (database introspection, filesystem blob adoption/hashing and
session metadata rewrites) remain with the database execution runtime, as do
`migration.ts` apply/execute and `migration.gen.ts`.

## Platform transport helpers

`client_tls` ports the client certificate sender contracts and selection for
Node, Bun and workerd: Node keeps one dispatcher per JSON certificate key
through an injectable agent factory, Bun attaches the certificate per request,
and workerd reports no sender. The native undici/Node fetch binding and Effect
layers remain with the platform runtime wiring.

`websocket_constructor` ports the pure constructor policy: Node picks HTTP vs
HTTPS proxy agents and rejects redirects, Bun forwards headers/protocols and a
non-empty proxy, and workerd accepts protocols but rejects an options object
with handshake headers as a TypeError. The actual Socket layer wiring remains
runtime work.

`ai_http_client` ports the AI HTTP client policy: case-insensitive User-Agent
defaulting, Bun's `timeout: false` request init, and the HTTPS client
certificate decision (pass through without TLS or for plain HTTP, fail on a
runtime without a sender, otherwise apply the sender and force redirects to
`error` unless the request requested `manual`). LayerNode composition and live
HTTP requests remain runtime work.

## Image helpers

`image` ports the host-supplied resizer branch: limits state/editor, base64 decode, size and decode error messages, resizer failure/invalid-output warning events and fallback precedence, allowed output MIME set, and exact base64 size enforcement. Throwing callbacks stand in for rejected promises; the Effect layer, dynamic Photon adapter loading, and the worker postMessage protocol stay with the runtime.

`image_photon` ports `photon-normalize.ts` against an injectable Photon binding with `Photon::Image` shared pointers standing in for wasm frees, and provides the Node/Bun/workerd wasm path providers with availability and the exact unavailable error. The concrete photon-node wasm module and worker runtime remain to be wired.

## PTY process contract

`pty_process` ports the `Proc`/`Opts`/`Disp`/`Exit` contracts, the workerd unavailable error, Node module resolution with `OPENCODE_NODE_PTY_PATH`, the Windows single-executable ConPTY flag, and Bun Windows Ctrl+C console preparation with its exact failure message and guaranteed close. Native `node-pty`/`bun-pty` module loading and the stateful PTY Service runtime remain platform/runtime work; spawn adapters forward over injectable bindings; native handles are owned by shared pointers.

## Environment files helpers

`schema::environment::Files` is a callback struct over injectable backend operations, with optional realpath/stream/writeStream callbacks empty when unsupported; the generic error channel of `writeStream` is fixed to `FileError`. `typeFollowing`/`exists`, `isValidReadRange` (matching JS safe-integer semantics on doubles), `paginate`, `stream` and `readAhead` port the upstream behavior. Read-ahead preserves the first-alone read, doubling chunk sizes, in-flight byte cap and three-read window, but launches later reads in concurrent batches of up to three via Asio awaitable operators rather than Effect's pull stream scheduler; results are still emitted in request order and stop at the first short read. The memory, local and process-backed exec helpers are now ported; the driver/Environment service composition and runtime environment test cases remain unported.

## Memory environment driver

`MemoryDriver` ports `makeMemoryDriver` as shared in-memory state over the `Files` callback contract, with complete overrides, `symlink`, and the failing spawner behavior. Its awaitable callbacks are lazy coroutines, so operations observe filesystem state when awaited like upstream Effect values. Paths follow Node `path.posix` resolution anchored at `/`, including intermediate symlink traversal, loop detection, root-preserving `remove("/")`, directory move destinations and the upstream failure messages. Errors carry `Failed.cause` as `{name:"Error", message:"..."}`. Listings sort by bytewise name order rather than JavaScript `localeCompare` because the C++ port has no locale collation dependency. `MemoryDriver::spawn` returns a `MemorySpawnError` with module `EnvironmentMemory`, method `spawn`, path-or-descriptor `pipeline` for non-standard commands, and a `Failed` cause; a shared `ChildProcessSpawner` runtime and Environment service composition are still pending, as is the process-backed driver.

## Local environment driver

`localFiles()` returns the host POSIX binding over `platform/file_ops`: `stat` keeps lstat semantics while content operations follow symlinks, listings use dirent kinds with an lstat fallback for unknown types, and missing `ENOENT`/`ENOTDIR` failures map to `NotFound` while other host failures become `Failed` with a JSON cause carrying the message plus `code`/`errno` when available. Range reads clamp to known sizes, treat zero-size entries as procfs/sysfs pseudo-files, validate ranges before statting, and preserve the empty-read short circuit. `stream` opens lazily on its first pull, drains in 64 KiB pages and closes through RAII; `writeStream` stages `.opencode-copy-<uuid>.tmp` beside the target (0600 for replacing a regular file, otherwise 0666 under the umask), skips empty chunks, copies only `mode & 0777` from an existing regular file, closes and renames, and cleans up the staged file on every failure. `closeStagedFile` ignores close exceptions and removes an unmoved temporary file. `makeLocalDriver` stores a `std::shared_ptr<platform::Spawner>` alongside the complete local override set, using the port's platform spawner abstraction in place of Effect's `ChildProcessSpawner`; Environment service composition and execution remain runtime work. The local conformance checks are grouped in one focused case rather than eleven separate cases because the shared conformance titles are already registered by the memory driver tests.


## Process-backed environment helpers

`execDefaults` runs one `sh -c` process per operation with `$1` as the target and `LC_ALL=C` plus inherited environment, preserving the exact GNU scripts, 44/45/46 classification protocol, 64 MiB data and 64 KiB error caps, trimmed failure text and malformed-output defects. Signal deaths map to `Failed` with `Process exited with signal SIG...`; `execSpawnToFile` checks leading dashes before spawning, writes merged output through the umask 077/mkdir/`set -C` wrapper, decides `detached` from `PathFlavor::isWindows()`, drains the always-piped stdout alongside stderr collection, reports a signal kill as `{code: null, signal}`, and attaches trimmed `outputError` only when a nonzero code has stderr. Difference: `SpawnedFileProcess::kill` takes a POSIX signal-name string and returns a typed error for unknown names instead of the upstream Effect kill options; `SpawnedFileProcess::exit` returns a fresh awaitable coroutine on each call rather than a memoized Effect value (the upstream `exit` Effect is likewise re-runnable). `SpawnToFileError::message()` returns its stored description, and `forceKillAfter` is carried on the input struct but not yet forwarded to the spawner. During `makeFiles` merge an explicitly empty optional callback (`realpath`, `stream`, `writeStream`) is treated as absent, leaving the corresponding fallback callback unset.

## Environment driver and index helpers

`environment::lazy` acquires a scoped backend on every Files operation and on spawn/spawnToFile, mapping acquire failures to `Environment.Failed` (with `transient` set through recursive classification) or a `PlatformError` description. Because the C++ port has no Effect Scope or tagged-error class, `AcquiredDriver` carries an explicit `release` callback invoked once by an RAII guard after the operation, and spawned processes or spawnToFile exit/kill callbacks keep a shared lease alive until their callbacks are destroyed. A generic `Json` cause is classified as transient for `Link.Closed`, recursive `WorkspaceDriver.Error.cause`, and serialized `Environment.Failed` with `transient: true`; `LinkClosedCause` and `workspace::ProviderError` overloads cover typed callers, and a failed direct `Failed` checks only its transient flag. `DriverOptions` mirrors upstream's omit of `local` and `available`; its `rg` option is a three-state optional function so an engaged empty function represents explicit `undefined` and suppresses the workspace `"rg"` default. `Environment.make` owns `local`, `available`, and `path`; `bare`, `local`, `workspace`, and `unavailable` port their defaults (POSIX paths, `sh`, host home/case sensitivity locally, `"rg"` where declared). `unavailable` acquires a failing lazy driver whose typed `Json` error message is the supplied cause message. The Effect `Environment.Service`, `CurrentWorkingDirectory`, `workingDirectoryResolver`, Location/AppNode layer, and worker-client runtime remain unported.

## Workspace connector helper

`workspace_connector::failClosed()` returns an `Interface` whose `connect(workspaceID)` synchronously builds the default lazy `Driver` for that ID, failing every operation with `This host has no workspaces to connect <id>` under module `WorkspaceConnector`. Because C++ has no Effect Service context here, `Interface` is a plain callback holder stored in the global AppNode graph by `workspace_connector::node()`. The workspace-backed connector (`Workspace.connectorNode`) and `Environments` service wiring remain unported.

## Environments dispatch helpers

`environments` ports the pure dispatch rules of `Environments` over an injectable `Source` standing in for EnvironmentHost, Workspace and Machines: local/bare host selection, lazy workspace environment construction, total `get` converting `Machines.NotFound` into a failing unavailable handle with the typed `{_tag:"Machines.NotFound", machine}` `Environment.Failed` cause, strict `lookup` returning `Workspace.NotFound` or `Machines.NotFound` without connecting, `has`, and availability returning Ready, Cold for an existing disconnected workspace, or Unavailable with the error message. `environment::unavailable(id, cause, message)` was added so removed machines retain their typed cause; the existing string overload still wraps a plain Error. `Availability` carries only the unavailable message string rather than the typed error object. The Effect `Environments.Service` layer, Workspace/Machines/EnvironmentHost nodes and live environments.test.ts cases remain unported.

## Ripgrep helpers

`ripgrep` ports the pure portion of `ripgrep.ts` and `ripgrep/binary.ts`: RawData text/base64 decode, `preview` around the first match with the same UTF-16 `TextBoundary` slicing and `TextEncoder.encodeInto` read semantics, per-`PathFlavor` result path normalization, invalid-pattern/glob/process failure classification, `rg --json` match record decoding with the 100-submatch cap, glob/find/grep argument builders, and `verifyDownload` using the same SHA-256 error message. Base64 decode is strict via the existing `util::base64ToBytes` and falls back to empty bytes on malformed input rather than reproducing Node's lenient decoder. The search Service (spawn, streaming rows, abort, error mapping), RipgrepBinary download/extract/AppNode Service, bundled asset contract and live `ripgrep.test.ts` cases remain unported.

## Job list helpers

`job_list` ports the pure `toItem`/`item` mapping and `read` fold from `packages/core/src/job/list.ts`. `Row.recovery` is the parsed JSON column value (as Drizzle's `mode: "json"` exposes), and `read` decodes it through the schema codec and skips invalid rows. `read` accepts an `Active` ordered map (setting an existing key replaces its value without changing insertion order) and sorts rows by `time_created` then `notification_id` to mirror the database query ordering. The `shell_persistent::present` helper now preserves an explicit `false` marker, matching upstream. The SQL query, SynchronizedRef locking, Effect span and Job service runtime remain unported, and `job.test.ts` runtime cases remain TODO.

## Reference list helpers

`reference_list` ports the pure `SourceMap` editor and `list` mapping from `packages/core/src/reference.ts`. The source map preserves JavaScript Map insertion order on replacement and removal. Listing copies `description` and `hidden` only when present on the source, includes local sources directly, and includes git sources only when `Repository.parse` succeeds for a remote reference and `validateBranch` accepts a non-empty branch; empty branches are treated as absent like JavaScript truthiness, and git paths use `Repository.cachePath` under the injected repos root. Effect State transforms, refresh/cache scheduling, polling fibers, Bus notification and the `reference.test.ts` runtime cases remain unported.

## File mutation helpers

`file_mutation` ports the pure async portions of `packages/core/src/file-mutation.ts` over the environment `Files` callbacks: `readText` BOM decoding, `readEditableText` strict whole-buffer UTF-8 validation with the exact `InvalidUtf8Error` message, `readOptionalText` mapping only `Environment.NotFound` to nullopt, and `syncTextBom` writing canonical BOM bytes only when they differ. The `FileAccess` transaction locks, `KeyedMutex`, `Effect` service layer and `write`/`append`/`writeTextPreservingBom` target orchestration remain unported, along with the live `file-mutation.test.ts` cases.

## Cross-session tool helpers

`cross_session` ports the pure portions of `packages/core/src/tool/plugin/cross-session.ts`: the `sessionOrigin` metadata key, lenient `Origin` decoding (requiring a `sessionID` starting with `ses`), the metadata builder, the exact `[From session ...]` notice prepended before each user message from another session, `CreateInput` and `PromptInput` validation, and the tool descriptions. Hook messages are handled as JSON objects with a top-level `metadata` field, matching the stored/hook message contract. The Effect plugin hooks, session/agent/model/environment/file-access runtime, tool registration, output messages and `tool-cross-session.test.ts` runtime cases remain unported.

## Instruction discovery helpers

`instruction_discovery` ports the pure portions of `packages/core/src/instruction-discovery.ts`: the `File` model, `filenames` with `AGENTS.md` and optional `CLAUDE.md` fallback, blank-line-separated `render`, and `renderUpdate` keyed by path. Updates list removals, then additions, then changes, use a context-3 jsdiff patch sliced from the first `@@` and JS `trimEnd` whitespace semantics, and choose the patch only when its UTF-16 length is strictly shorter than the replacement rendering, matching the upstream output. The Effect `State`/`Service` layer, Bus notifications, watcher/config/HTTP discovery, instruction source registration and `instruction-discovery.test.ts` runtime cases remain unported.

## MCP lifecycle helpers

`mcp_lifecycle` ports the pure state machine of `packages/core/src/mcp/lifecycle.ts`. Effect's `Latch.Latch` is represented by a copyable `Latch` handle backed by shared atomic state, so `settle` opens the same latch held by every copy of a `Starting` phase. `Phase` and `Transition` are `std::variant` types sharing the `Disabled`, `NeedsAuth` and `Failed` payload structs; `Retained` reuses the saved tool model and stores skills as JSON values. `Retain` follows upstream exactly: it replaces or clears retained data on `Starting`/`Idle`, preserves an engaged `Failed`/`NeedsAuth` unchanged (including its previous retained value), clears retained data when absent, and leaves `Disabled` untouched. The MCP service/client runtime, socket and timer lifecycle model tests, and `lifecycle.test.ts` integration cases remain unported.

## Interactions job helpers

`interactions_job` ports the pure portion of `packages/ai/src/protocols/utils/interactions-job.ts`: the `Content`, `Step`, `NativeUsage`, `InteractionError` and `Interaction` codecs (with unknown usage keys preserved in `rest` and lenient modality token arrays), the `STATUS` and `FAILURE` tables, last-segment error-code canonicalization, `blocked`, `reported`, `toUsage`, `modelOutputs` and the `path`/`cancel` helpers. Upstream's `optionalNull` fields are represented as `std::optional` and omitted when encoding absent values, like the existing Gemini codecs; `errorCode` trims JavaScript whitespace and applies ASCII uppercasing, and JSON objects use the port's sorted-key codec. The `make` closure (`decodeStart`, `jobStatus`, `decodeAssets`, `reported` over route output and Effect media-protocol integration) and the Google Interactions protocol/provider/test rows remain unported.

## Grep and glob model renderers

`tool_render` ports the pure `toModelContent` output of `tool/plugin/glob.ts` and the private `note`/`render` plus exported `toModelContent` of `tool/plugin/grep.ts`. Output joins lines with `\n`; line and notice sizes use UTF-8 byte length like `Buffer.byteLength`, while the long-line match note tests UTF-16 length (`util::jsLength`) against `MAX_LINE_CHARS`. The grep byte budget reserves room for the notice using the total match count, then reports the shown count in the emitted notice, matching upstream. The `Plugin` registrations, tool input schemas, permission/FileAccess/Ripgrep/Location integration and live plugin/search tests remain unported.
