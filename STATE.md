# State

Current milestone: M1 (schema, util).

Just finished:
- Util pure-logic modules (46 rows): base64, binary, bom, duration, encode,
  hash, path, record, text-boundary, uuid, abort, activity-calendar, artifact,
  execute-output, go-models, open, session-mention, session-title-fallback,
  session-turn, teardown, patch, flock, global-roots, global, media, qr.
- Schema foundations (44 rows): codec framework (ObjectDecoder + Codec<T>),
  identifier, go-refusal, llm, money, model-compatibility, integration-id,
  session-metadata, instruction, instruction-entry, workspace-id, project-id,
  location, event runtime (Definition/durable/ephemeral/inventory/latest/
  durableMap), event-log, form, credential, connection, integration,
  provider, model (model.test.ts passes), tool content/freeform slice,
  session-id, agent (agent.test.ts passes), permission, automation
  (automation.test.ts passes), artifact, blob-store, command, snapshot,
  lsp/location/server/models-dev events, pty-ticket, token-usage, file-diff,
  permission-saved, reference.

Next step:
- Continue schema in dependency order: session-message, session, session-event,
  project, workspace, plugin, mcp, pty, push, vcs, prompt, skill, question,
  rpc, shell, filesystem, environment, then config/*, event-manifest +
  contract-hygiene + compatibility + v1 isolation tests. tool.ts stays TODO
  until its execution contract is ported.

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace for builds.
- util glue still TODO: fs-util, glob (needs a minimatch-compatible matcher),
  process, cross-spawn-spawner, npm, npm-config, effect/*, runtime/*,
  observability/*, heap-snapshot, no-timeout-fetch, process-signal, retry,
  runtime-import, effect-flock.
- Branded upstream strings are std::string aliases; validation lives in
  codecs/functions instead of distinct types (see ARCHITECTURE.md).
- Automation.durationMillis parses Effect-style duration strings locally; move
  it to a shared util when config/warming needs the same parser.
