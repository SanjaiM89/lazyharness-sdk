# State

Current milestone: M1 (schema, util). Schema 138/139, util 51/75 at last gate status.

Just finished:
- Util pure-logic modules (46 rows): base64, binary, bom, duration, encode,
  hash, path, record, text-boundary, uuid, abort, activity-calendar, artifact,
  execute-output, go-models, open, session-mention, session-title-fallback,
  session-turn, teardown, patch, flock, global-roots, global, media, qr,
  retry (asio coroutine), process-signal, heap-snapshot.
- Schema (~66 src rows): codec framework, identifier, go-refusal, llm, money,
  model-compatibility, integration-id, session-metadata, instruction,
  instruction-entry, workspace-id, project-id, location, event runtime,
  event-log, form, credential, connection, integration, provider, model,
  session-id, agent, permission, automation, artifact, blob-store, command,
  snapshot, lsp/location/server/models-dev events, pty-ticket, token-usage,
  file-diff, permission-saved, reference, machine, push, job, worktree,
  question, vcs, filesystem, environment, space, usage limits, websearch,
  session stats, skill, rpc, mcp, prompt, shell, session-message,
  session-error, config/* (all sections + aggregate), session-asset,
  session-inbox, tui-event, session-event, session (Info, ListAnchor,
  ListFilter with string transforms, base64url ListCursor),
  credential-legacy, persistent-pty, session-transfer,
  session-context-usage, permission-v1, filesystem-v1, session-v1,
  legacy-event-v1 (v1/), session-legacy, event-manifest,
  durable-event-manifest, generate, index barrel.
- Schema tests ported: agent, automation, event, form, go-refusal,
  identifier, model, workspace-id, session-message, session-error,
  token-usage, vcs, worktree, mcp, config, session-event (+ terminal),
  session (+ cursor), session-inbox, session-asset, tui-event,
  credential-legacy, persistent-pty, session-transfer,
  session-context-usage, permission-v1, filesystem-v1, session-v1,
  legacy-event-v1 (v1/), session-legacy, event-manifest,
  durable-event-manifest, generate, index barrel.

Next step:
- Remaining schema src: tool.ts execution contract (stays TODO with a
  note until ported), generate.ts, index.ts.
- Schema is complete except tool.ts (execution contract, ported with
  core tools).
- Then util glue: glob/fs-util (needs minimatch), process/spawner, npm,
  effect/*, runtime/*, observability/* (see session.md section 10).
  no-timeout-fetch stays TODO until the HTTP client lands (M2/M5).

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace.
- A duplicate agent session (ses_d6188d6d4ffec740yYMbqn4f43) was writing to
  this workspace in parallel on 2026-12-23; it was interrupted at the user's
  request. Its last commits (276c1e7, b24de3f, 08ccee5) are kept and verified.
  Do not run two sessions in one workspace: they share build-gate/, ledger.tsv
  and CMakeLists.
- SessionEvent Durable/All payload unions are not ported as types yet; the
  manifest unit should build them from Definitions()/DurableDefinitions().
- Branded upstream strings are std::string aliases; validation lives in
  codecs/functions instead of distinct types (see ARCHITECTURE.md).
- Automation.durationMillis parses Effect-style duration strings locally; move
  it to a shared util when config/warming needs the same parser.
