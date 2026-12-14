# Codelab sources

- [`../CODELAB.md`](../CODELAB.md) is the codelab. `make codelab-check` runs
  every command in it and checks every output it shows (CI does too).
- [`brake.c`](brake.c) is the C client its steps build and run.
- [`claat_head.md`](claat_head.md) is the front matter and the two opening
  pages of the version in QNX's official codelabs
  ([qnx/codelabs#146](https://github.com/qnx/codelabs/pull/146)), which use
  claat's format. `python3 tools/codelab_to_claat.py` writes that version
  from this template and `../CODELAB.md`, so the two cannot drift apart.
