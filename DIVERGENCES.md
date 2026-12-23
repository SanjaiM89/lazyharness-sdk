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
  clone under the generation's `.sources` directory (npm links local
  directories instead of copying them).

## Runtime imports (`packages/util/src/runtime/import.*.ts`)

- Dynamic JS module loading maps to `dlopen`/`dlsym` of shared objects;
  `resolveModule` searches the caller directory and its parents for `name`
  and `libname` with a shared-object extension instead of Node's package
  resolution. Both the Bun and Node upstream implementations use this one
  platform-neutral loader.

## Process API (`packages/util/src/process.ts`)

- `runStream` delivers lines through a `LineHandler` callback instead of a
  lazy Effect `Stream`; the handler runs before the next chunk is read, which
  gives the same backpressure but no pull-based laziness.
- `RunOptions::stdinStream` is a pull function returning chunks instead of an
  Effect `Stream<Uint8Array>`.
- Abort signals use `std::stop_token` instead of `AbortSignal`.
