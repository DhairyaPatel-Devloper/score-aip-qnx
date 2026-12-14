# Security (/docs/how-it-works/security)

Four layers, each answered by the QNX kernel rather than by anything the client says: who may do what, who may use the safety lane, what the running service can still do, and what code it can run.

<Mermaid caption="Every request passes the kernel's record of its sender. A safety load needs one more answer from the kernel." chart="flowchart TB\nreq[\"A request arrives<br/>(the kernel filled in _msg_info)\"] --> perm{\"secpol class scoreai:<br/>does the sender have<br/>load, invoke, lifecycle, admin?\"}\nperm -- \"no\" --> denied[\"SCOREAI_EDENIED,<br/>counted, logged\"]\nperm -- \"yes\" --> safe{\"a load of a<br/>safety-domain model?\"}\nsafe -- \"no\" --> run[\"served\"]\nsafe -- \"yes\" --> able{\"ConnectClientInfoAble(scoid,<br/>scoreai/safety)\"}\nable -- \"holds it\" --> run\nable -- \"does not, or error\" --> refused[\"SCOREAI_EDENIED,<br/>written to the black box\"]\nclassDef paint fill:#FFD400,stroke:#FFD400,color:#05080B\nclassDef lane fill:#151d25,stroke:#8a949e,color:#f3f5f6\nclassDef stop fill:#2a1416,stroke:#FF5A4E,color:#ffd9d6\nclassDef go fill:#0f2219,stroke:#31D07C,color:#d6ffe8\nclass denied,refused stop\nclass run go\nclass able paint\n" />

## Least privilege per operation [#least-privilege-per-operation]

| Permission | Needed for |
|---|---|
| `load` | opening a session on a signed package |
| `invoke` | running inference |
| `lifecycle` | register, verify, activate, approve, rollback, remove, shadow |
| `admin` | developer-mode loads of unsigned models |

On QNX these are permissions of a custom secpol class, `scoreai`, checked with `secpol_check_permission()` against the `_msg_info` the kernel filled in for the message: the client cannot claim to be someone else. With a policy loaded, the client's type must be allowed (`allow <client_t> <score-aip type> : scoreai invoke;`). Without one, libsecpol's documented rule applies: a group named in the service's environment, or root. `-s` refuses to run without a policy. `scoreai status` prints what is in force. The Linux server mimics the same group rules with `SO_PEERCRED`.

## Only trusted apps get the safety lane [#only-trusted-apps-get-the-safety-lane]

Safety-domain models run inline at the caller's priority and have a fixed number of sessions. A QM app that opened one could take its sessions or hold its runtime while the brake loop waits. The `load` permission says nothing about criticality, so safety loads get a second check:

<Steps>
<Step>
At start-up the service creates its own ability, `scoreai/safety`, with `procmgr_ability_create(name, PROCMGR_ADN_ROOT)`. Root processes hold it by default; others only if a security policy grants it, or a parent keeps it for them across `setuid()`.
</Step>

<Step>
For a load whose deployment rule says `safety`, it calls `ConnectClientInfoAble()` on the message's `scoid` with that ability. The kernel answers from what it keeps for the sending process. An error fails closed.
</Step>

<Step>
A refusal is `SCOREAI_EDENIED`, logged with the client's pid, counted as a denial and written to the black box.
</Step>
</Steps>

```text title="demo_safety_gate on QNX OS 8.0 (safety_gate.txt)"
  [PASS] a client holding scoreai/safety opens the safety model
  [PASS] the child could drop its ability
  [PASS] without the ability the safety model is refused
  [PASS] the same client still opens the QM planner
  [PASS] a locked ability cannot be taken back: still refused
```

## What the service gives up [#what-the-service-gives-up]

Start-up needs privilege: attaching paths, creating the ability, starting sporadic workers. The running service needs almost none. Right after its paths are attached it makes one `procmgr_ability()` call that denies **30 abilities** for root and non-root and locks them (`PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK`), so not even root can hand them back:

<Accordions type="single">
<Accordion title="Denied and locked (30)">
Spawn, fork, setting uid, gid and type, physical memory, I/O privileges, interrupts, the path space, creating abilities, enabling privileged ones, debugging or reading other processes, reboot, the clock, mounting, chroot and others.
</Accordion>

<Accordion title="Kept on purpose">
`priority`, because priority inheritance must still boost a serving thread above the unprivileged limit when a high-priority client calls. Peer memory, signals and public channels, which shared-memory handles and event delivery may involve.
</Accordion>

<Accordion title="If the call fails">
The service logs it and keeps running; the status file reports how many abilities are locked. The QNX run shows `lockdown: 30 abilities denied and locked after start-up`.
</Accordion>
</Accordions>

## No new code after start-up: `-X` [#no-new-code-after-start-up--x]

Runtimes open their libraries when the service lists them, just before the lockdown, so once it serves the service needs no new executable code at all. `-X` then also denies and locks `prot_exec` (mapping a file as code, which `dlopen()` does) and `prot_write_and_exec` (any other executable mapping or `mprotect()`). A hijacked service can then bring no code of its own: no library, no executable memory, and with spawn and fork already gone, no other program.

```text title="the QNX status file with -X (nocode.txt)"
lockdown:   32 abilities denied and locked after start-up
code:       no new code after start-up (-X: prot_exec and prot_write_and_exec denied and locked)
```

If the call fails the service exits instead of serving without what was asked for. The Linux build gets the same rule from a seccomp filter on every thread, which is how CI tests it.

## Signed models [#signed-models]

Every model is checked before it runs: an Ed25519 signature over the exact manifest bytes by a key in the trust store, the SHA-256 of every file and the aggregate hash, the bill of materials as a listed file, and a signed rollback floor. The whole lifecycle is on the [model lifecycle](/docs/how-it-works/model-lifecycle) page.

## Every threat, its control, and the code [#every-threat-its-control-and-the-code]

<Accordions type="multiple">
<Accordion title="Which model runs">
A modified, unsigned or wrongly signed model. Control: Ed25519 over the exact manifest bytes, SHA-256 of every file, a verified record required to activate and checked again. Code: `core/aip_pkg.c`.
</Accordion>

<Accordion title="Downgrades">
Rolling back to a known-vulnerable version. Control: the signed `rollback.min_version` floor, `ROLLBACK_FORBIDDEN`. Code: `aip_pkg_rollback()`.
</Accordion>

<Accordion title="Bad updates, before they act">
A verified version that answers wrongly on this car's inputs. Control: shadow mode, with `shadow_frames=N` as a gate. Code: `shadow_start`, `shadow_gate` in `core/aip_core.c`.
</Accordion>

<Accordion title="Who may do what">
An app installing models or loading unsigned ones. Control: per-operation permissions against the kernel's `_msg_info`. Code: `os/qnx/aip_access_qnx.c`.
</Accordion>

<Accordion title="The safety path">
A QM app holding the safety model. Control: the `scoreai/safety` ability, checked by the kernel per load. Code: `safety_allowed()`.
</Accordion>

<Accordion title="The system, if the service is compromised">
Spawning processes, physical memory, I/O, interrupts, new paths, a new identity. Control: 30 abilities denied and locked. Code: `lockdown()` in `os/qnx/aip_server_qnx.c`.
</Accordion>

<Accordion title="Code in the service">
Loading a library or making memory executable. Control: `-X`. Code: `os/qnx/aip_nocode_qnx.c`.
</Accordion>

<Accordion title="Large inputs">
The service writing into, or reading past, a client's buffer. Control: a single-use, read-only `shm_create_handle()` bound to the service's pid. Code: `map_handle()`.
</Accordion>

<Accordion title="What a model is asked">
Inputs outside what it was trained on, NaN or infinite. Control: the signed operating-domain monitor, on a private copy the model then runs on. Code: `core/aip_monitor.c`.
</Accordion>

<Accordion title="Availability">
Hostile messages, clients that die mid-request, a request that crashes the service in a loop, a hang. Control: strict size checks, `close_ocb` clean-up, the supervisor, the heartbeat. Code: `core/aip_supervise.c`.
</Accordion>
</Accordions>

The full table, with the known gaps, is in [Security](/docs/project/security).