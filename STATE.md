# State

Current milestone: M1 (schema, util).

Just finished:
- M0 skeleton (vcpkg manifest, gate/asan/ubsan presets, Catch2 smoke).
- util batch 1: base64, binary, bom, duration, encode, hash, path, record,
  text-boundary, uuid + their tests. All green on gate and asan presets.

Next step:
- util batch 2: read and port abort, activity-calendar, artifact, execute-output,
  go-models, heap-snapshot, media, no-timeout-fetch, open, patch, process,
  process-signal, qr, retry, session-mention, session-title-fallback,
  session-turn, teardown, glob, fs-util, flock, effect/*, observability/*,
  runtime/* (in that order, smallest dependency first).

Open problems:
- vcpkg is not committed; it must exist at ../vcpkg in the workspace for builds.
- Glob needs a minimatch-compatible matcher; decide between a vcpkg port and a
  faithful in-repo implementation when the row is taken.
