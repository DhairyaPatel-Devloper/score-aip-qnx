# Formats (/docs/project/formats)

Every file format score-aip reads or writes. All integers are little-endian;
all floats are IEEE-754 binary32.

## Model package (S-CORE draft, ai_platform PR #19) [#model-package-s-core-draft-ai_platform-pr-19]

A package is a directory (or a tar of one):

```
my-perception-1.0.0/
  manifest.json              what the package is; signed
  signatures/manifest.sig    Ed25519 signature over the exact bytes of manifest.json
  model/perception.aipw      the model
  bom/ai-bom.spdx.json       AI bill of materials (SPDX 3 style)
```

`manifest.json` (compact JSON, keys in a fixed order, built by `tools/aipkg.py`):

| Field | Example | Meaning |
|---|---|---|
| `name` | `my-perception` | package id: lower case, digits, `-`, `_`, `.` |
| `version` | `1.0.0` | SemVer 2.0 |
| `hash` | `sha256:9f0e...` | aggregate: SHA-256 over the records `"<path>\0<file hash>\n"` of `files`, in order |
| `files` | `[{"path": "model/perception.aipw", "hash": "sha256:..."}, ...]` | every payload file, sorted by path, unique, relative, no `.` or `..` segments; must include the BOM |
| `runtime` | `aip-native-mlp>=1.0.0` | runtime id and lowest version |
| `interface` | `{"inputs": [{"name": "scan", "dtype": "float32", "shape": [1, 65]}], "outputs": [...]}` | tensor names, types and shapes |
| `safety` | `QM` | the author's declaration; the deployment decides the domain |
| `signature` | `signatures/manifest.sig` | path of the detached signature |
| `rollback` | `{"min_version": "1.0.0"}` | rollback never goes below this version |
| `bom` | `bom/ai-bom.spdx.json` | path of the AI BOM, also listed in `files` |

The signature is 64 bytes, raw or as 128 hex characters. Trusted public keys
are 32-byte Ed25519 keys stored as 64 hex characters in `<trust>/*.pub`. A
key's id is the first 8 bytes of SHA-256 of the key, in hex.

The schema is vendored at `third_party/score_model_package/manifest.schema.json`.

## Store (on the target) [#store-on-the-target]

```
<store>/<name>/<version>/            package copy, published with rename()
<store>/<name>/<version>/.verified   verification record
<store>/<name>/<version>/.lkg        approved last-known-good (empty file)
<store>/<name>/ACTIVE                active version, one line
<store>/<name>/HISTORY               one line per activation
<store>/<name>/.staging.*, .old.*    transient, during register
<store>/<name>/.removing.*           transient, during remove; finished when the store opens
<store>/<name>/.removed.<version>    "hash=sha256:<aggregate>" of a removed version that
                                     verified: it can only be registered again with that hash
```

`.verified`:

```
hash=sha256:<aggregate>
key_id=<16 hex>
runtime=<runtime id> <runtime version>
verified_at=<unix seconds>
```

Load refuses a version whose record is missing or whose runtime changed, and
re-hashes the model bytes it hands to the runtime.

## Deployment configuration (`deploy.conf`) [#deployment-configuration-deployconf]

One rule per line: a package name or a prefix ending in `*`, a domain, and
optional parameters. `#` starts a comment. The first matching rule wins.

```
perception         safety   max_sessions=32
planner            qm       max_new_tokens=96 max_sessions=8
stub-*             safety
tamper-*           qm
```

| Parameter | Meaning |
|---|---|
| `max_sessions` | sessions on this model across all clients (0: no limit) |
| `max_new_tokens` | LLM: tokens generated per request at most (default 96) |
| `budget_us` | timing admission: activation refuses a version whose p99 on this computer is over it |
| `monitor=enforce` | refuse every input outside the model's trained domain (`SCOREAI_EDOMAIN`); the default only flags it |
| `shadow_frames` | activating a version other than the active one needs a shadow run of it beside the active version on at least this many frames (`SHADOW_PENDING` otherwise); the first version and a rollback are never held back |

## AIPW v1: dense network (runtime `aip-native-mlp`) [#aipw-v1-dense-network-runtime-aip-native-mlp]

```
offset  size   field
0       4      "AIPW"
4       4      version = 1
8       4      n_layers (1..16)
12      4      in_dim
then per layer:
        4      in   (must equal the previous layer's out; the first: in_dim)
        4      out
        4      activation: 0 none, 1 ReLU
        4*in*out   weights, row major [out][in]
        4*out      bias
```

The file must end exactly after the last layer. The perception model is
65 → 128 → 64 → 4 (16,964 parameters) with the input standardisation folded
into the first layer.

## AIPM v1: operating-domain monitor (`monitor/domain.aipm`) [#aipm-v1-operating-domain-monitor-monitordomainaipm]

Optional file of a model package, listed in the manifest's `files` with its
SHA-256 like the model (`aipkg build --monitor`). Little-endian, nothing may
follow the last field:

| Offset | Field |
|---|---|
| 0 | `"AIPM"` |
| 4 | u32 version = 1 |
| 8 | u32 n: input elements (float32); must equal the model's input size / 4 |
| 12 | u32 n_groups (1 to 16) |
| 16 | n_groups x 48 bytes: u32 first, u32 last (element range, inclusive), u32 flags (bit 0: 0 means "no reading", not checked or scored), u32 0, char name[24], char unit[8]. The groups cover every element exactly once |
| | f32 lo[n], f32 hi[n]: the trained bounds (finite, lo <= hi) |
| | u32 novelty: 0 or 1. If 1: f32 threshold (> 0), f32 mean[n], f32 scale[n] (> 0), u32 net_len, then an AIPW v1 network of net_len bytes with n inputs and n outputs |

Verification checks the file against the manifest's single float32 input
(0.6.1 on): a monitor that does not fit makes the package
`INVALID_PACKAGE`. `tools/aipkg.py domain <package>` prints it.

A value is outside if it is NaN or below lo or above hi (unless its group
says 0 is no reading and it is 0). The novelty score is the mean of
`(net(z)[i] - z[i])^2` over the readings, with `z = (x - mean) / scale`,
divided by the threshold. perception's groups: `range` (elements 0 to 63,
metres, 0 = no return) and `ego_speed` (64, m/s).

## AIPL v1: tiny Llama (runtime `aip-native-llm`) [#aipl-v1-tiny-llama-runtime-aip-native-llm]

```
offset  size   field
0       4      "AIPL"
4       4      version = 1
8       4      dim
12      4      hidden (feed-forward width)
16      4      n_layers
20      4      n_heads (dim / n_heads even)
24      4      vocab (2..255)
28      4      seq_len
32      vocab, padded to a multiple of 4: one byte per token (the character)
then float32 tensors, in this order:
        tok        vocab x dim      (also the output projection: tied)
        rms_att    n_layers x dim
        wq, wk, wv, wo   n_layers x dim x dim each
        rms_ffn    n_layers x dim
        w1         n_layers x hidden x dim
        w2         n_layers x dim x hidden
        w3         n_layers x hidden x dim
        rms_final  dim
```

The planner is dim 96, hidden 256, 4 layers, 4 heads, 68 characters,
sequence length 128 (449,760 parameters). Decoding is greedy; generation stops
after `\n` or `max_new_tokens`.

## Wire protocol (v5) [#wire-protocol-v5]

`include/aip_proto.h` defines fixed-layout structs, the same on both
transports. Protocol 3 (release 0.3.0) added HELLO and the status fields for
the version, the safety lane, the abilities locked and the last crash.
Protocol 4 (release 0.5.0) adds `detail[112]` to `aip_msg_pkg_t`: what the
service measured or found, such as the timing admission at activation
(`scoreai_pkg_detail()`), and the error code `BUDGET_EXCEEDED` (14).
Protocol 5 (release 0.6.0) adds the operating-domain monitor: `mon_flags`,
`mon_novelty` and `mon_detail[64]` at the end of `aip_msg_invoke_t`, the
monitor counters and latest detail at the end of `aip_msg_model_stats_t`,
and the request flag `AIP_INV_IN_DOMAIN` (0x4); a refused request ends with
`SCOREAI_EDOMAIN` (-14).

| Command | Code | Request → reply |
|---|---|---|
| HELLO | 0x9A | `aip_msg_hello_t` (client protocol and version) → service protocol, version, pid; `SCOREAI_EVERSION` if the protocols differ. First request on every connection |
| STATUS | 0x90 | → `aip_msg_status_t` |
| LOAD | 0x91 | `aip_msg_load_t` (name, constraint) → session, version, domain |
| UNLOAD | 0x92 | session → result |
| INVOKE | 0x93 | `aip_msg_invoke_t` + input (≤ 16 KiB inline, or a shared-memory handle) → header + output |
| CANCEL | 0x94 | session → result |
| MODEL_STATS | 0x95 | index → per-model metrics |
| PKG | 0x96 | lifecycle operation → result, package error, detail |
| PKG_LIST | 0x97 | index → package state |
| INVOKE_ASYNC | 0x98 | `aip_msg_invoke_async_t` (invoke header, registered event) + input → ticket (QNX) |
| COLLECT | 0x99 | `aip_msg_collect_t` (ticket) → invoke reply + output, `SCOREAI_EBUSY` until done (QNX) |

Package operations (`aip_msg_pkg_t.op`): REGISTER 1, VERIFY 2, ACTIVATE 3,
ROLLBACK 4, APPROVE 5, REMOVE 6 (0.6.10 on), SHADOW 7 (0.6.18 on). SHADOW
with a version starts a shadow of it, with `-` stops it, with `?` reports in
the detail, as `on=1 v=1.1.0 vs=1.0.0 n=1850 agree=1621 differ=229
dropped=0 err=0 queued=0 p99_us=27 k=4 dmax=13`, and with `?r<i>` gives row
i of the class matrix, `r=<i>` followed by one count per shadow class. The
report travels as text, so the message layout and protocol 5 stay;
`scoreai_pkg_shadow_report()` parses it. A service before 0.6.18 answers
SHADOW with `SCOREAI_EINVAL` and `INVALID_ARGUMENT` and no detail, which the
client reports as `SCOREAI_ENOSYS`. Error code 16, `SHADOW_PENDING`, is new
in 0.6.18.

On QNX each command is a `devctl` code in class `_DCMD_MISC` that encodes the
struct size, so a client and service built from different headers fail with
`ENOSYS` instead of misreading each other. On Linux one `SOCK_SEQPACKET`
message carries an `aip_frame_t` (command, request id, length, status) and the
payload.

## Black box (`include/aip_blackbox.h`) [#black-box-includeaip_blackboxh]

A shared-memory object named `/scoreai-bb` plus the service endpoint with
every `/` and `.` replaced by `_` (`/scoreai-bb_dev_score_aip` on QNX,
`/scoreai-bb_tmp_scoreai_sock` for the Linux default), mode 0600:

| Field | Meaning |
|---|---|
| `magic`, `layout` | `0x53434242` ("SCBB"), layout 1 |
| `pid`, `version` | the instance writing it |
| `clean_exit` | 1 after an orderly shutdown; 0 after a crash |
| `t_start_ns` | its start, `CLOCK_MONOTONIC` |
| `head` | events written so far (atomic) |
| `e[64]` | ring of `aip_bb_entry_t`: `seq` (event number + 1, written last), `t_ns`, `event` (1 start, 2 end, 3 load, 4 unload, 5 refused, 6 domain), `client_pid`, `session`, `domain`, `status`, `prio`, `dur_us`, `model[32]`. A domain event (0.6.4) marks a change of the session's operating-domain verdict: `status` holds the `SCOREAI_MON_*` flags when its input went outside, 0 when it came back, and `dur_us` the novelty in thousandths of the threshold |

The post-mortem file `/tmp/scoreai-postmortem-<pid>.txt`
(`SCOREAI_POSTMORTEM_DIR` moves it) lists the ring with times relative to
the last event.

## Drive trace (`demo_drive -j`) [#drive-trace-demo_drive--j]

One JSON object per line, every 100 ms, then a `RESULT` line. The dashboard
replays it (`?trace=`, or baked in with `tools/make_replay.py`).

```json
{"t": 12.3, "os": "qnx", "v": 18.3, "obst": 42.0, "kind": "pedestrian", "road": "wet",
 "cls": "BRAKE", "raw": "CAUTION", "mode": "AEB BRAKE", "fault": 0, "collisions": 0,
 "perc": {"n": 615, "last_us": 52.1, "p50_us": 48.0, "p99_us": 95.2, "max_us": 310.4,
          "misses": 0, "deadline_ms": 10, "prio": 30, "rt": 1, "served_prio": 30,
          "model_p50_us": 14.3, "ipc_p50_us": 58.1, "unavail": 1},
 "dom": {"out": 1, "held": 0, "frames": 120, "held_frames": 14,
         "detail": "ego_speed 2.57 m/s below the trained 2.92"},
 "plan": {"text": "PLAN ...", "status": "partial", "ver": "1.1.0", "ms": 401.2,
          "queue_ms": 120.5, "cpu_ms": 22.4, "served_prio": 10, "tokens": 23, "n": 12, "full": 9, "partial": 3,
          "timeout": 0, "deadline_ms": 400},
 "load": {"clients": 2, "reqs": 310, "tokens": 15000, "qm_cpu_pct": 96.0},
 "svc": {"restarts": 1, "outage_ms": 30.3, "qm_sched": "SCHED_SPORADIC ...", "access": "secpol ..."},
 "models": {"perception": "1.0.0", "planner": "1.1.0", "lkg": "1.0.0"},
 "shadow": {"live": 1, "ver": "1.1.0", "against": "1.0.0", "n": 1005, "agree": 825, "dropped": 0,
            "p99_us": 27, "top_n": 97, "top_was": "CAUTION", "top_said": "CLEAR"},
 "lat": [48, 51, 47],
 "events": [{"t": 8.0, "kind": "reject", "text": "refused planner 1.0.0 at register: ..."}]}
```

`perc.model_p50_us` and `perc.ipc_p50_us` split a median answer into the
time in the model and the trip through the service around it (message
passing, checks, copies). `perc.unavail` counts frames that found the
service away (they run the fail-safe and are not deadline misses);
`svc.restarts` and `svc.outage_ms` say how often the perception client came
back from a service restart and how long the last gap was, from the kill.
`cls` is the decision the car acts on and `raw` the classifier's output in
that frame (`MISS` when it gave no answer). `dom` (0.6.0 on) is the
operating-domain monitor's verdict on that frame's answer (`out`), whether
the lane rule held the car because the scan showed its lane occupied
within 20 m (`held`), how many answers so far were outside and held, and
the latest detail. The decision follows a more
severe class at once and a milder one only after 25 frames (500 ms) that all
agree, so one noisy frame can raise caution but never lower it.
`perc.served_prio` and `plan.served_prio` are the priorities the last
requests ran at inside the service (QNX: equal to `perc.prio` through
message-driven priority inheritance). `plan.cpu_ms` is the CPU time of the
last plan (per-thread CPU clock);
`load.qm_cpu_pct` is the CPU time of all planner and assistant requests so
far as a share of one core. `shadow` (0.6.19 on, only with `demo_drive -S`)
is the latest report of the perception version running in shadow, read once
a second: frames compared, how many agreed, copies dropped, its p99, and its
commonest disagreement (it said `top_said` where the active version said
`top_was`, `top_n` times). `live` is 0 once the service has restarted,
which ends a shadow; the numbers are then its last report. Asynchronous requests (QNX only) add two messages. `aip_msg_invoke_async_t`
is an invoke header, then the client's registered `struct sigevent` in a
64-byte field, then the ticket and result the service fills in; inline input
follows it. `aip_msg_collect_t` carries the ticket in and an invoke-style
result header out, followed by the output bytes (`SCOREAI_EBUSY` until the
request has finished).

`lat` holds the last 50 perception round trips in
microseconds; `events` the last 8 decisions (kinds: `info`, `reject`, `breach`, `upgrade`, `health`,
`rollback`, `fault`). The example values are illustrative.

## Heartbeat object (alive supervision) [#heartbeat-object-alive-supervision]

`score-aip -W` creates `/scoreai-hb-<supervisor pid>` (POSIX shared memory,
mode 0600) and passes its name to the service in `SCOREAI_HEARTBEAT`
(core/aip_heartbeat.h):

| Field | Type | Meaning |
|---|---|---|
| `magic` | u32 | `0x53434842` ("SCHB") |
| `period_ms` | u32 | beat period, 50 |
| `beat_ns` | atomic u64 | `CLOCK_MONOTONIC` time of the last healthy beat; 0 before the first |
| `stalls` | atomic u32 | beats skipped because the core's lock stayed busy |
| `pid` | atomic i32 | the service that beats |

The supervisor sets `beat_ns` to 0 before each start; the service writes
its first beat once its endpoint is up, so a non-zero `beat_ns` tells the
supervisor the service got through start-up (from 0.6.3). The supervisor
kills the service when `beat_ns` is older than `SCOREAI_HANG_MS` (default
500, 0 = off), or still 0 `SCOREAI_START_MS` after the spawn (default
10000, 0 = off; from 0.6.4), and unlinks the object when it exits.

---

*From [docs/FORMATS.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/FORMATS.md) in the repository.*