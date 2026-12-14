# Try it (/docs/quickstart)

Everything starts from one script in the repository, `./twinlane`. With no argument it picks the best demo this computer can run: QNX OS 8.0 in QEMU if the QNX SDP 8.0 is installed, otherwise the same code on Linux.

```sh title="the one command"
git clone https://github.com/DhairyaPatel-Devloper/score-aip-qnx && cd score-aip-qnx
./twinlane
```

<Callout title="No time to install anything?">
The [drive demo](/demo) replays the drive recorded on QNX OS 8.0 in the real dashboard, in your browser. Jump to any moment: the brake, the forged update, the crash.
</Callout>

## Pick where to run it [#pick-where-to-run-it]

<Tabs items={["QNX in a VM","Linux, no QNX","A QNX board"]} defaultIndex={0}>
<Tab value="QNX in a VM">
This is the full product: the service as a QNX resource manager, the drive, and the live dashboard served from inside QNX to your browser.

<Steps>
<Step>
### Install the QNX SDP 8.0 and three tools [#install-the-qnx-sdp-80-and-three-tools]

The QNX Software Development Platform 8.0 is free for non-commercial use: sign in to myQNX and [get the licence](https://qnx.com/getqnx), then install it with the QNX Software Center. It usually lands in `~/qnx800`. Then add the emulator and the disk-image tools:

```sh
sudo apt install qemu-system-x86 mtools dosfstools
```

KVM makes the virtual machine fast; `./twinlane` uses it when `/dev/kvm` is writable.
</Step>

<Step>
### Check this computer [#check-this-computer]

```sh
./twinlane check
```

Every line it prints that says what is needed comes with the command that fixes it. Run it again until nothing is missing.
</Step>

<Step>
### Run [#run]

```sh
./twinlane qnx
```

It makes the QNX image if there is none (`mkqnximage`), builds everything with `qcc`, boots QNX OS 8.0 in QEMU, starts the service and the drive, and opens the dashboard at `http://localhost:8080` as soon as QNX serves it. Ctrl-C stops the machine.
</Step>

<Step>
### Break it on purpose [#break-it-on-purpose]

The drive kills the service with SIGKILL at 38 s and you watch the car keep its fail-safe. In the QNX console you can also run `scoreai crash`, `scoreai freeze`, `scoreai status` or `cat /dev/score/status`.
</Step>
</Steps>
</Tab>

<Tab value="Linux, no QNX">
The same code builds and runs on Linux, which is how CI tests every change. On Linux there is no priority inheritance and no sporadic budget: the dashboard shows that difference.

```sh
./twinlane linux
```

Open `http://localhost:8080`. The drive loops; from another shell, kill the service and watch it come back:

```sh title="in another shell"
SCOREAI_SOCKET=<the socket it prints> build/linux/scoreai crash
```

It needs `gcc` and `make`, nothing else.
</Tab>

<Tab value="A QNX board">
On a board that runs QNX OS 8.0 and accepts ssh, one command builds for it, copies it over and starts it there:

```sh
./twinlane install user@board-address
```

For a Raspberry Pi or another 64-bit Arm board, build for its architecture:

```sh
ARCH=aarch64le ./twinlane install user@board-address
```

The dashboard is then at `http://board-address:8080`.
</Tab>
</Tabs>

## Run every test on QNX [#run-every-test-on-qnx]

```sh
./twinlane test
```

This is the run behind every number on this site. It builds with `qcc`, boots QNX, runs every demo and benchmark (5 to 8 minutes), and writes them to `results/qnx-<date>/`. Then:

```sh
cat results/qnx-*/summary.txt                  # every line should end rc=0
cat results/qnx-*/check_drive.txt              # the drive trace, checked
python3 tools/compare_results.py results/linux-20261213 results/qnx-*/   # QNX next to Linux
```

The [results pages](/docs/results) show the run committed on <Num of="run.date" />.

## What the commands do [#what-the-commands-do]

| Command | What it does |
|---|---|
| `./twinlane` | QNX in QEMU if the SDP is installed, else Linux |
| `./twinlane qnx` | Check, make the image if missing, build with `qcc`, boot QNX, start the service and the drive, open the dashboard |
| `./twinlane linux` | The same drive on Linux, dashboard at `http://localhost:8080` |
| `./twinlane install HOST` | Build for a QNX board, copy it over ssh, start it there |
| `./twinlane test` | The full QNX run, written to `results/qnx-<date>/` |
| `./twinlane check` | Only check what the QNX path needs, with fixes |

The step-by-step version, with what to do when something fails, is the [QNX runbook](/docs/guides/runbook-qnx). The [codelab](/docs/guides/codelab) walks through the service in 17 steps.