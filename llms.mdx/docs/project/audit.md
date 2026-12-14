# Audit (/docs/project/audit)

What we checked before calling 0.4.0 done, what we found, and what we
changed. Every finding has a verdict: fixed, with the commit, or not a bug,
with the reason.

## Scope and tools [#scope-and-tools]

| Check | Tool | Covers |
|---|---|---|
| Static analysis | gcc 13.3 `-fanalyzer` | every C source of ours: `core/`, `backends/` (from 0.6.12), `client/`, `os/linux/`, `tools/`, `demo/` (not `third_party/`) |
| Static analysis | clang 18.1 `--analyze` | the same files |
| Static analysis | cppcheck 2.13 (`warning`, `performance`, `portability`) | the same files |
| Memory and undefined behaviour | ASan and UBSan builds, `make test` | every unit test and demo (CI on every push) |
| Data races | ThreadSanitizer build, `make test` | the same (CI on every push) |
| Hostile clients | `demo_fuzz` against an ASan + UBSan build of the service | 200,000 random and truncated messages (10 rounds of 20,000) |
| QNX sources | `make qnx-check`: every QNX source compiled against a stub sysroot written from the QNX 8.0 docs, warnings as errors | `os/qnx/`, core, backends, client, CLI, demos |
| Claims | a script that lists every QNX API the README, Devpost text and architecture doc name, and looks for it in the code | 32 names |

Not covered here: a real `qcc` build and a run on QNX 8.0. Those come from
the QNX run (`scripts/qnx_run.sh all`, docs/RUNBOOK_QNX.md).

## Findings [#findings]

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

## Results [#results]

- Static analysis after the fixes: no finding left except A6.
- Fuzzing: 200,000 hostile messages in 77 s; the service stayed up, answered
  every well-formed request, leaked no connection, and ASan and UBSan
  reported nothing.
- `make test`: 322 unit checks, the kernel-trace parser tests, every demo end
  to end: all pass. `make qnx-check`: OK.
- Claims: all 32 QNX API names in the README, the Devpost text and
  docs/ARCHITECTURE.md appear in the code.

## Re-audit of the 0.6.0 code (13 December) [#re-audit-of-the-060-code-13-december]

The new monitor (`core/aip_monitor.c`) and every file 0.6.0 changed
(`aip_core.c`, `aip_pkg.c`, `client/scoreai.c`, `demo_drive.c`,
`demo_odd.c`, the CLI and the Linux server) went through the same tools:
gcc 13.3 `-fanalyzer` and clang 18.1 `--analyze` report nothing; cppcheck
2.13 (`--enable=warning,performance,portability`) reported one thing,
fixed:

| # | Finding | Fix |
|---|---|---|
| A7 | `aip_core_load()` tested the connection for NULL when recording the black-box event but not before `load_impl()` used it (cross-file null dereference). Every transport passes a real connection, so it could not happen, but nothing said so | refuse a NULL connection with `SCOREAI_EINVAL` first (older than 0.6.0; found now) |

The monitor's parser rejects malformed files field by field (unit tests for a
truncated file, a wrong magic, a group past the last input, a wrong input
size); `make sanitize` (ASan + UBSan) runs all tests, `demo_odd` and the
drive with the monitor on, clean.

## Re-audit of the 0.6.3 and 0.6.4 code (13 December) [#re-audit-of-the-063-and-064-code-13-december]

Every file the two releases changed went through the same three tools:
`core/aip_supervise.c` (SIGCHLD wait, start-up rules), `core/aip_blackbox.c`
(whole-word summary, domain events), `core/aip_heartbeat.c`,
`core/aip_core.c`, `tools/scoreai_cli.c` and `os/linux/aip_server_linux.c`.
cppcheck 2.13 reports nothing. gcc 13.3 `-fanalyzer` and clang 18.1
`--analyze` report only A6 again (`lc_unref()` and the reader's clean-up,
lines 129, 190, 432 and 435 now): the same reference count, unchanged, still
not a bug. Nothing new.

These releases also checked their own tests. Every new test was run before
its fix and seen failing for the reason it names: the restart after a crash
(241 ms, then 45 ms), the orderly stop reported as a crash, the summary cut
mid-word, the start-up hang (the supervisor still waiting at the test's
30 s timeout), `scoreai wait` against another protocol (3 s and the wrong
message), the missing help, the missing domain events. Two were checked by
mutation as well: the codelab checker fails on a wrong class in step 6 or a
misspelled path in step 15, and the post-mortem test fails when the
reader's domain branch is removed. ASan + UBSan and ThreadSanitizer run all
of it in CI, clean (PRs #65 and #66).

## Re-audit of the 0.6.9 to 0.6.11 code, and the runtimes (13 December, 0.6.12) [#re-audit-of-the-069-to-0611-code-and-the-runtimes-13-december-0612]

The audits above ran the analysers on `core/`, `client/`, `os/linux/`,
`tools/` and `demo/`, but not on `backends/`: the runtimes that parse model
bytes (AIPW, AIPL) were never statically analysed. They are now in scope,
with everything 0.6.9 to 0.6.11 added or changed: `backends/` (all five,
the ONNX Runtime adapter with C API 14), `core/aip_pkg.c` (remove, the
rollback target, the removed-version record), `core/aip_core.c`,
`client/scoreai.c`, `os/linux/aip_nocode_linux.c` (the seccomp filter),
`os/linux/aip_server_linux.c`, `tools/scoreai_cli.c` and `tests/fake_ort.c`.

cppcheck 2.13 reports nothing. gcc 13.3 `-fanalyzer` and clang 18.1
`--analyze` report only A6 again (`lc_unref()` and the reader's clean-up,
now lines 130, 191, 433 and 436): the same reference count, unchanged. The
runtimes and the new code: nothing.

The new tests were seen failing first, or broken on purpose:
- the ONNX Runtime adapter's tests fail when `interrupt()` does nothing
  (2 checks), without the one-thread setting (1), and when the runtime is
  not `qm_only` (1 unit check and both safety-domain refusals end to end);
- removal: its tests did not build before the store had it; the compiler's
  `-Wsizeof-array-argument` (an error in `make qnx-check`) caught a
  `sizeof` of an array parameter in the refactored rollback, which would
  have cut versions longer than seven characters;
- `-X`: `test_nocode` fails without `SECCOMP_FILTER_FLAG_TSYNC` (the thread
  started before the lock), without the `execve` rule, and without the
  `PROT_EXEC` test; it was red (unresolved symbol) before the filter
  existed;
- CI tools: the old `apt-get update && apt-get install` exits 100 here
  with a source the proxy refuses, as packages.microsoft.com did on
  GitHub's runner; `scripts/ci_tools.sh` installs.

## Fuzzing the operating-domain monitor (13 December, 0.6.7) [#fuzzing-the-operating-domain-monitor-13-december-067]

`demo_fuzz` sent its invokes to random session handles, which almost never
name a real session, so hostile input bytes never reached a model or the
monitor that checks them first. It now also opens a real perception
session and sends it random 32-bit patterns with planted NaNs, infinities,
denormals and the largest finite float, wrong sizes now and then, and the
in-domain-only flag half the time; every reply must be answered, refused
as outside the domain, rejected as invalid, or timed out. Against the ASan
+ UBSan build (UBSan stopping at the first error), 100,000 rounds: 224,348
malformed raw messages, 100,000 random API calls and 100,000 hostile inputs
to perception (43,851 answered, 43,656 refused, 12,493 rejected, 0 other),
no sanitizer report, no leak (`results/linux-20261213/fuzz-0.6.7.txt`). The
end-to-end test runs the same phase with 1,500 rounds in every CI job,
including the sanitizer ones.

## Prototype check against the QNX 8.0 documentation (13 December, 0.6.0) [#prototype-check-against-the-qnx-80-documentation-13-december-060]

CI compiles the QNX code against stub headers (`tests/qnx_sysroot`), so a
prototype written wrong in a stub would compile here and fail under qcc. The
calls least likely to be right from memory were checked against their QNX
SDP 8.0 reference pages, together with how the code uses each result:

| Call | 8.0 synopsis (abridged) | How the code uses it | Page |
|---|---|---|---|
| `secpol_check_permission()` | `int (const struct _msg_info *info, uint32_t otype, const secpol_permission_t *permission)` | `info` from the resource manager context, `otype` = `secpol_type_id()` (check by operation), 0 means allowed | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_check_permission.html) |
| `secpol_get_permission()` | `secpol_permission_t *(secpol_file_t *handle, ...class..., ...permission..., flags)` | `NULL` handle, class `scoreai`; flags `SECPOL_PERM_STRICT` with `score-aip -s` (no policy then means deny all), else 0 | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_get_permission.html) |
| `secpol_get_policy_id()` | `int (uint32_t *policy_id)`, 0 = no policy | names the policy in `scoreai status` | [link](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/secpol_get_policy_id.html) |
| `ConnectClientInfoAble()` | `int (int scoid, struct _client_info **info_pp, const int flags, struct _client_able abilities[], const int nable)`; `info_pp` may be `NULL`; each entry's `flags` is set to 1 if the client holds the ability | `NULL` info, one entry, `able.flags != 0` means allowed, -1 fails closed | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/connectclientinfoable.html) |
| `procmgr_ability_create()` | `int (const char *name, unsigned flags)`, flags are privilege domains; a negative errno on error; a later call for the same ability returns its ID | `PROCMGR_ADN_ROOT`, so a restarted service gets the same ID | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/procmgr_ability_create.html) |
| `procmgr_ability_lookup()` | `int (const char *name)` | demos look up `scoreai/safety` to drop it | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/process_Ability_creating.html) |
| `shm_create_handle()` | `int (int fd, pid_t pid, int flags, shm_handle_t *handlep, unsigned options)`, single use, only for `pid` | read-only handle for the service's PID, options 0 | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/shm_create_handle.html) |
| `shm_open_handle()` | `int (shm_handle_t handle, int flags)` | `O_RDONLY`, then `mmap()` | [link](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/shm_open_handle.html) |

All eight match the stubs and the code.

0.6.3 added the supervisor's wait for SIGCHLD, checked the same way:

| Call | 8.0 synopsis and behaviour | How the code uses it | Page |
|---|---|---|---|
| `sigtimedwait()` | `int (const sigset_t *set, siginfo_t *info, const struct timespec *timeout)`; the timeout is a relative interval on `CLOCK_MONOTONIC`; -1 with `EAGAIN` when it expires, `EINTR` when a caught signal interrupts; `EINVAL` if `tv_nsec` is 1e9 or more. The page warns that a signal arriving just before it is blocked is lost, and suggests a flag set by a handler | `info` `NULL`; 50 ms (the heartbeat period) or 1 s; every return just means "look again". The lost-signal race is covered without a handler: a child that dies before SIGCHLD is blocked stays a zombie, and `waitpid(WNOHANG)` runs before every wait | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/sigtimedwait.html) |
| `sigprocmask()` | `int (int how, const sigset_t *set, sigset_t *oset)`; on QNX it changes the calling thread's mask, and a signal every thread blocks stays pending on the process | the supervisor is single-threaded, so its thread mask is the process mask: SIGCHLD is blocked once the child is spawned (the child is not born with it blocked) and unblocked before the next spawn; a death still pending then is discarded, as SIGCHLD's default is to ignore it | [link](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/sigprocmask.html) |

Earlier checks against the same
documentation: `_NTO_CHF_COID_DISCONNECT` and `_PULSE_CODE_COIDDEATH`
(`ChannelCreate()`), and that `trace_logi()`/`trace_logf()` need no
`PROCMGR_AID_TRACE`. The real proof is still the qcc build:
`scripts/qnx_run.sh doctor` checks the SDP before it, and the runbook
asks for the full error text if a header differs.

## How to repeat it [#how-to-repeat-it]

```sh
# static analysis (from the repository root)
INC="-Iinclude -Icore -Iclient -Ithird_party/jsmn -Ithird_party/monocypher \
     -isystem third_party/onnxruntime -DAIP_HAVE_STUB -DAIP_HAVE_MLP -DAIP_HAVE_LLM -DAIP_HAVE_ONNX"
for f in core/*.c backends/*.c client/*.c os/linux/*.c tools/*.c demo/*.c; do
  gcc -std=gnu11 -D_GNU_SOURCE -O1 $INC -fanalyzer -c "$f" -o /dev/null
  clang -std=gnu11 -D_GNU_SOURCE $INC --analyze "$f" -o /dev/null
done
cppcheck -q --std=c11 --enable=warning,performance,portability -D_GNU_SOURCE -DAIP_HAVE_ONNX \
    -Iinclude -Icore -Iclient -Ithird_party/onnxruntime --suppress=missingIncludeSystem \
    core backends client os/linux tools demo

# sanitizers and races
make sanitize && make tsan

# fuzzing: start an ASan build of the service (see tests/e2e_linux.sh), then
build/asan/demo_fuzz 20000
```

---

*From [docs/AUDIT.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/AUDIT.md) in the repository.*