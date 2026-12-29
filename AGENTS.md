# Repository Rules

## Version Updates

Use `version.txt` as the single source of truth for the project version.

When updating the version:

1. Edit `version.txt` to the target semantic version, for example `0.2.6`.
2. Run `python3 scripts/sync_version.py` from the repository root.
3. Review and commit every metadata file changed by the script.

Do not manually update version fields in package metadata when they can be synchronized by `scripts/sync_version.py`. If a new versioned metadata file is added, update `scripts/sync_version.py` so it is derived from `version.txt`.

## Multithreading and Language Bindings

- Independent operations and instances must run concurrently. Never serialize
  workloads with a global lock.
- Release runtime locks (including the Python GIL) during blocking and
  CPU-intensive native work. Access runtime objects only under the required lock.
- Keep borrowed buffers and native handles alive throughout the operation.
  Avoid unnecessary PCM copies. Copy thread-local errors on the calling OS thread.
- Reject overlapping mutable operations on one instance unless explicitly
  supported. Capture must allow stop to interrupt a blocked read.
- Document ownership, lifetimes and concurrency. Add concurrency regression
  tests for new or modified bindings. Benchmark performance-sensitive changes
  with one and multiple threads.
- Use the current native API. Remove obsolete APIs and compatibility wrappers.
