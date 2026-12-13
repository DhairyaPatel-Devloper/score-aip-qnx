# Third-party code

| Directory | What | Version | Licence |
|---|---|---|---|
| `jsmn/` | jsmn, a minimal JSON tokenizer (zserge/jsmn) | commit `25647e6` | MIT (`jsmn/LICENSE`) |
| `monocypher/` | Monocypher, Ed25519 signature check and SHA-512 (LoupVaillant/Monocypher) | commit `cb85237` | BSD-2-Clause or CC0-1.0 (`monocypher/LICENCE.md`) |
| `score_model_package/` | `manifest.schema.json` and the example manifest from the Eclipse S-CORE AI Model Package draft, eclipse-score/ai_platform PR #19 | PR head `ef4083f` | Apache-2.0 (`manifest.schema.json.license`) |

The S-CORE schema is a draft from an open pull request. We vendor it unchanged
so CI can check that every package we build validates against it
(`tests/test_manifest_schema.py`).
