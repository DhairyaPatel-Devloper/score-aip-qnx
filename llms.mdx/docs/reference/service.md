# score-aip: the service (/docs/reference/service)

One process serves every model. Start it once at boot, supervised:

```sh title="QNX OS 8.0"
score-aip -W -Q cpu=1 -S /data/scoreai/store -K /data/scoreai/trust -c /data/scoreai/deploy.conf
```

<Callout title="On QNX">
The service is a resource manager at `/dev/score/aip`, with its live state as a file at `/dev/score/status`. `-W` runs it under its own supervisor, `-Q` sets the co-pilot lane's sporadic workers (priority, budget, period, CPU), and `-X` gives up `prot_exec` once it serves.
</Callout>

## Options and environment [#options-and-environment]

```text
usage: score-aip [-L socket] [-S store] [-K trust_dir] [-c deploy.conf] [-D] [-s] [-X]
          [-Q workers=N,hi=P,lo=P,budget_ms=B,period_ms=T,cpu=C] [-v] [-W]
  -D  developer mode: allow unsigned raw-path loads (admin permission)
  -W  supervise: run the service as a child and restart it if it dies
  -s  strict: without SECPOL_*_GID variables only root may call
  -X  no new code once serving: no library loads, no executable memory, no exec
      (a seccomp filter on every thread; the service exits if the kernel refuses)
environment:
  SCOREAI_HANG_MS=500         -W: kill a service whose heartbeat is this old (0: off)
  SCOREAI_START_MS=10000      -W: kill a service that has not come up in this long (0: off)
  SCOREAI_POSTMORTEM_DIR=/tmp where the next instance writes a crashed one's black box report
  SCOREAI_ORT_LIB=path      the ONNX Runtime library (default libonnxruntime.so.1 or .so on the
                            loader path); without one, ONNX packages are refused
  SECPOL_scoreai_<perm>_GID   only this group may <perm>: load, invoke, lifecycle, admin, safety
```