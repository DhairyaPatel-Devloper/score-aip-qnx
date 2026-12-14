# scoreai: the command line (/docs/reference/cli)

`scoreai` talks to the service through the same client library an application uses. On QNX it opens `/dev/score/aip` (or `$SCOREAI_DEVICE`); on Linux the UNIX socket in `$SCOREAI_SOCKET`.

```sh title="usage"
scoreai [-p path] <command> [options]
```

## status [#status]

Version, uptime, access rules, requests, last crash.

```sh
status
```

```sh title="example"
scoreai status
```

## wait [#wait]

Block until the service answers (default 5 s).

```sh
wait [-t s]
```

```sh title="example"
scoreai wait -t 10
```

## top [#top]

Live per-model metrics.

```sh
top [-i ms] [-n count]
```

```sh title="example"
scoreai top -i 500
```

## models [#models]

Loaded models, one line each, with monitor counts packages and the S-CORE lifecycle.

```sh
models | rollback <name>
```

```sh title="example"
scoreai models
```

## pkg [#pkg]

Run a verified version beside the active one, never answering; pkg shadow &lt;name&gt;: what they agreed on; pkg shadow &lt;name&gt; -: stop it.

```sh
pkg shadow <name> <version>
```

```sh title="example"
scoreai pkg install models/packages/planner-1.0.0
```

## plan [#plan]

Ask the planner (an LLM), with a deadline run a perception model; -s refuses an input outside what it was trained on.

```sh
plan [-d ms] "<scene>"
```

```sh title="example"
scoreai plan -d 15 "SCENE pedestrian 18m ego 42kmh wet"
```

## crash [#crash]

SIGKILL the service, as a crash would.

```sh
crash [-f]
```

```sh title="example"
scoreai crash
```

## freeze [#freeze]

SIGSTOP the service, as a hang would.

```sh
freeze [-f]
```

```sh title="example"
scoreai freeze
```

## blackbox [#blackbox]

The flight recorder: the service's last 64 events.

```sh
blackbox
```

```sh title="example"
scoreai blackbox
```

## version [#version]

Library, protocol and service versions.

```sh
version
```

```sh title="example"
scoreai version
```

## help [#help]

This text (also -h, --help).

```sh
help
```

## The full help text [#the-full-help-text]

```text
scoreai: talk to score-aip, the AI platform service

usage: scoreai [-p path] <command> [options]
  -p path   the service (QNX: $SCOREAI_DEVICE or /dev/score/aip;
            Linux: $SCOREAI_SOCKET or /tmp/scoreai.sock)

commands:
  status                          version, uptime, access rules, requests, last crash
  wait [-t s]                     block until the service answers (default 5 s)
  top [-i ms] [-n count]          live per-model metrics
  models                          loaded models, one line each, with monitor counts
  pkg list | install <dir> | register <dir> | verify|activate|approve|remove <name> <version>
      | rollback <name>           packages and the S-CORE lifecycle
  pkg shadow <name> <version>     run a verified version beside the active one, never
                                  answering; pkg shadow <name>: what they agreed on;
                                  pkg shadow <name> -: stop it
  plan [-d ms] "<scene>"          ask the planner (an LLM), with a deadline
  perceive [-d ms] [-s] [-m package] <obstacle_m> <speed_mps>
                                  run a perception model; -s refuses an input
                                  outside what it was trained on
  crash [-f]                      SIGKILL the service, as a crash would
  freeze [-f]                     SIGSTOP the service, as a hang would
  blackbox                        the flight recorder: the service's last 64 events
  version                         library, protocol and service versions
  help                            this text (also -h, --help)
```