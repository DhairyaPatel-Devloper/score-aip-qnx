# ONNX Runtime 1.29.1, the real library (14 Dec 2026)

Output of `tests/ort_real.sh`, run twice by the onnx-check workflow
(`.github/workflows/onnx-check.yml`) on GitHub's ubuntu-24.04 runner:

1. at commit 0b18291, 10 of 10:
   https://github.com/DhairyaPatel-Devloper/score-aip-qnx/actions/runs/49150556534
2. at commit 2284fde, which adds the cost of one Loop pass, 11 of 11:
   https://github.com/DhairyaPatel-Devloper/score-aip-qnx/actions/runs/49151950974
   A run that finishes did 100,000 passes in 115 ms inside ONNX Runtime,
   1.15 µs a pass, so the stopped run (2.5 billion passes) would have taken
   about 48 minutes.

The job downloaded one file, `onnxruntime-linux-x64-1.29.1.tgz`, checked its
SHA-256 (a28d7d65acafc06fb0f416cb409998773f5314c7eebf77caf907812831cdfc67)
and loaded `lib/libonnxruntime.so.1` with `SCOREAI_ORT_LIB`.

| File | What |
|---|---|
| `ort_real.txt`, `ort_real-2.txt` | the checks and the RESULT line of each run |
| `demo_onnx-1.29.1.txt`, `demo_onnx-1.29.1-2.txt` | one network, two runtimes: 64 of 64 the same class, scores within 7.6e-06 (round trips: p50 49.1 µs against 51.1 µs for the built-in runtime in run 1, 73.1 against 65.1 µs in run 2, within the runner's spread) |
| `demo_onnx-1.29.1-X.txt` | the same under `-X` |
| `service-ort.log`, `service-nocode.log` | the service logs, with ONNX Runtime's own lines |
