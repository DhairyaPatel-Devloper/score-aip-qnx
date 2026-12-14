# ONNX Runtime 1.29.1, the real library (14 Dec 2026)

Output of `tests/ort_real.sh`, run by the onnx-check workflow
(`.github/workflows/onnx-check.yml`) on GitHub's ubuntu-24.04 runner at
commit 0b18291:
https://github.com/DhairyaPatel-Devloper/score-aip-qnx/actions/runs/49150556534

The job downloaded one file, `onnxruntime-linux-x64-1.29.1.tgz`, checked its
SHA-256 (a28d7d65acafc06fb0f416cb409998773f5314c7eebf77caf907812831cdfc67)
and loaded `lib/libonnxruntime.so.1` with `SCOREAI_ORT_LIB`.

| File | What |
|---|---|
| `ort_real.txt` | the 10 checks and the RESULT line |
| `demo_onnx-1.29.1.txt` | one network, two runtimes: 64 of 64 the same class, scores within 7.6e-06 |
| `demo_onnx-1.29.1-X.txt` | the same under `-X` |
| `service-ort.log`, `service-nocode.log` | the service logs, with ONNX Runtime's own lines |
