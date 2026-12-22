# State

Current milestone: M1 (schema, util).

Just finished:
- Util pure-logic modules: base64, binary, bom, duration, encode, hash, path,
  record, text-boundary, uuid, abort, activity-calendar, artifact,
  execute-output, go-models, open, session-mention, session-title-fallback,
  session-turn, teardown, patch, flock, global-roots, global, media, qr.
  All green on the gate preset.
- Schema foundations: codec framework (src/schema/codec.hpp), identifier,
  go-refusal, llm, money, model-compatibility, integration-id,
  session-metadata, instruction, instruction-entry, workspace-id, project-id,
  location, event (runtime Definition/durable/ephemeral/inventory/latest/
  durableMap), event-log.

Next step:
- Continue schema in dependency order: form (uses event definitions), credential,
  connection, integration, provider, tool, model + model.test.ts.

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace for builds.
- util glue still TODO: fs-util, glob (needs a minimatch-compatible matcher),
  process, cross-spawn-spawner, npm, npm-config, effect/*, runtime/*,
  observability/*, heap-snapshot, no-timeout-fetch, process-signal, retry,
  runtime-import, effect-flock.
- Branded upstream strings (WorkspaceID, SessionID, ...) are std::string
  aliases; validation lives in codecs/functions instead of distinct types.
