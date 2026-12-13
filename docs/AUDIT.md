# Audit, 13 December 2026 (release 0.4.0)

What we checked before calling 0.4.0 done, what we found, and what we
changed. Every finding has a verdict: fixed, with the commit, or not a bug,
with the reason.

## Scope and tools

| Check | Tool | Covers |
|---|---|---|
| Static analysis | gcc 13.3 `-fanalyzer` | every C source of ours: `core/`, `client/`, `os/linux/`, `tools/`, `demo/` (not `third_party/`) |
| Static analysis | clang 18.1 `--analyze` | the same files |
| Static analysis | cppcheck 2.13 (`warning`, `performance`, `portability`) | the same files |
| Memory and undefined behaviour | ASan and UBSan builds, `make test` | every unit test and demo (CI on every push) |
| Data races | ThreadSanitizer build, `make test` | the same (CI on every push) |
| Hostile clients | `demo_fuzz` against an ASan + UBSan build of the service | 200,000 random and truncated messages (10 rounds of 20,000) |
| QNX sources | `make qnx-check`: every QNX source compiled against a stub sysroot written from the QNX 8.0 docs, warnings as errors | `os/qnx/`, core, backends, client, CLI, demos |
| Claims | a script that lists every QNX API the README, Devpost text and architecture doc name, and looks for it in the code | 32 names |

Not covered here: a real `qcc` build and a run on QNX 8.0. Those come from
the QNX run (`scripts/qnx_run.sh all`, docs/RUNBOOK_QNX.md).

## Findings

| ID | Found by | Where | Finding | Verdict |
|---|---|---|---|---|
| A1 | gcc, clang | `core/aip_supervise.c` | `score-aip -W` started with an empty argument list (argc 0) would call `posix_spawnp()` with a NULL path | Fixed: the supervisor refuses to start without a program to run |
| A2 | clang | `os/linux/aip_server_linux.c` | `SCOREAI_SOCKET` was read with two `getenv()` calls; the second result was used unchecked | Fixed: read once |
| A3 | gcc | `demo/demo_mixed.c` | two allocations used without a check | Fixed: checked, the demo exits with a message |
| A4 | clang | `demo/demo_drive.c` | the kill and package threads were joined when two global flags were set, not when the threads had started | Fixed: each thread is joined only if `pthread_create()` succeeded |
| A5 | cppcheck | `tools/scoreai_cli.c` | `scoreai perceive` read four scores even if the service returned fewer bytes | Fixed: zero-initialised, and a short reply is reported as an error |
| A6 | gcc, clang | `os/linux/aip_server_linux.c` (`lc_unref()` and the reader thread's clean-up) | use after free of the connection after `lc_unref()` | Not a bug: a reference count. The reader thread holds its own reference until after it has joined the executor; each queued job holds one more. The analysers cannot see the count, so they assume any `lc_unref()` may free. ThreadSanitizer and ASan runs of the same paths are clean |

The fixes are in commit `fix: five small robustness bugs found by static
analysis`. None of A1 to A5 could be reached by a client of the service:
A1 needs a broken `exec`, A2 a racing environment change, A3 to A5 live in
demos and the CLI.

## Results

- Static analysis after the fixes: no finding left except A6.
- Fuzzing: 200,000 hostile messages in 77 s; the service stayed up, answered
  every well-formed request, leaked no connection, and ASan and UBSan
  reported nothing.
- `make test`: 322 unit checks, the kernel-trace parser tests, every demo end
  to end: all pass. `make qnx-check`: OK.
- Claims: all 32 QNX API names in the README, the Devpost text and
  docs/ARCHITECTURE.md appear in the code.

## How to repeat it

```sh
# static analysis (from the repository root)
for f in core/*.c client/*.c os/linux/*.c tools/*.c demo/*.c; do
  gcc -std=gnu11 -D_GNU_SOURCE -O1 -Iinclude -Icore -Iclient -Ithird_party/jsmn \
      -Ithird_party/monocypher -fanalyzer -c "$f" -o /dev/null
  clang -std=gnu11 -D_GNU_SOURCE -Iinclude -Icore -Iclient -Ithird_party/jsmn \
      -Ithird_party/monocypher --analyze "$f" -o /dev/null
done
cppcheck -q --std=c11 --enable=warning,performance,portability -D_GNU_SOURCE \
    -Iinclude -Icore -Iclient --suppress=missingIncludeSystem core client os/linux tools demo

# sanitizers and races
make sanitize && make tsan

# fuzzing: start an ASan build of the service (see tests/e2e_linux.sh), then
build/asan/demo_fuzz 20000
```
