# Model lifecycle (/docs/how-it-works/model-lifecycle)

A model is code: it decides what the car does. So every model is a versioned package with a signature, hashes and a bill of materials, and the service checks all of it before anything runs. Packages follow the Eclipse S-CORE model package draft ([ai_platform PR #19](https://github.com/eclipse-score/ai_platform/pull/19)), vendored in `third_party/score_model_package`.

<Story name="signed" caption="A forged or edited update is refused before it can run. The car keeps the model it has." />

## What is in a package [#what-is-in-a-package]

<Files>
<Folder name="perception-1.0.0" defaultOpen>
<File name="manifest.json  (name, version, every file's SHA-256, interface, runtime, rollback floor)" />

<Folder name="signatures" defaultOpen>
<File name="manifest.sig  (Ed25519 over the exact manifest bytes)" />
</Folder>

<Folder name="model" defaultOpen>
<File name="perception.aipw  (the network, 68 KB)" />
</Folder>

<Folder name="monitor" defaultOpen>
<File name="domain.aipm  (what it was trained on: bounds and a novelty network)" />
</Folder>

<Folder name="bom" defaultOpen>
<File name="ai-bom.spdx.json  (the AI bill of materials)" />
</Folder>
</Folder>
</Files>

```json title="models/packages/perception-1.0.0/manifest.json (abridged)"
{
  "name": "perception",
  "version": "1.0.0",
  "hash": "sha256:89b50e19c63cb471…",
  "files": [
    { "path": "bom/ai-bom.spdx.json", "hash": "sha256:b4215a7584743d2a…" },
    { "path": "model/perception.aipw", "hash": "sha256:39b71cf38fe3df64…" },
    { "path": "monitor/domain.aipm", "hash": "sha256:5caeccb3b0db7d50…" }
  ],
  "runtime": "aip-native-mlp>=1.0.0",
  "interface": {
    "inputs":  [{ "name": "scan",   "dtype": "float32", "shape": [1, 65] }],
    "outputs": [{ "name": "scores", "dtype": "float32", "shape": [1, 4] }]
  },
  "signature": "signatures/manifest.sig",
  "rollback": { "min_version": "1.0.0" },
  "bom": "bom/ai-bom.spdx.json"
}
```

Which lane a model runs in is not in the package. The integrator decides it in the deployment configuration, with its limits:

```text title="models/deploy.conf"
perception         safety   max_sessions=32 budget_us=2000
perception-xl      safety   max_sessions=4 budget_us=2000
perception-onnx    qm       max_sessions=8
planner            qm       max_new_tokens=96 max_sessions=8
```

## The lifecycle [#the-lifecycle]

<Mermaid caption="A version's life in the store. Every arrow is checked, and every change is an atomic rename; the table says what each one checks." chart="stateDiagram-v2\n[*] --> Registered: register\nRegistered --> Verified: verify\nRegistered --> Refused: forged or edited\nVerified --> Shadow: shadow\nShadow --> Verified: report\nVerified --> Active: activate\nVerified --> Refused: too slow here\nActive --> Approved: approve\nApproved --> Active: rollback\nRefused --> [*]\nclassDef bad fill:#2a1416,stroke:#FF5A4E,color:#ffd9d6\nclassDef good fill:#FFD400,stroke:#FFD400,color:#05080B\nclass Refused bad\nclass Active good\n" />

| Operation | What it checks |
|---|---|
| register | schema, sorted unique paths, no traversal; the same name and version with other bytes is `IDENTITY_CONFLICT`; staged, then published by `rename()` |
| verify | signature by a trusted key, every file's SHA-256, the aggregate hash, the BOM is a listed file, the runtime is here; writes `.verified` |
| activate | requires `.verified`, verifies again, passes the timing admission if the deployment sets a budget, writes `ACTIVE` and `HISTORY` atomically |
| approve | marks a verified version last-known-good |
| rollback | the newest approved, verified predecessor; never below the signed `rollback.min_version` (`ROLLBACK_FORBIDDEN`) |
| remove | refuses the active version and the one a rollback would pick; remembers a removed version's hash |
| shadow | runs a verified, inactive version on copies of the active one's requests and compares |
| load | resolves a name and a constraint (`*`, `=`, `>=`, `^`) to the active version and returns its verified bytes |

A session opened before a switch keeps running the version it opened; new loads get the new one. Signed models stay resident after their last session closes, so the next load does not hash them again.

### The store [#the-store]

<Files>
<Folder name="<store>" defaultOpen>
<Folder name="perception" defaultOpen>
<Folder name="1.0.0" defaultOpen>
<File name="…  (a copy of the package, published by rename)" />

<File name=".verified  (written by verify: key id, aggregate hash)" />

<File name=".lkg  (written by approve: last-known-good)" />
</Folder>

<File name="ACTIVE  (the active version, atomic write)" />

<File name="HISTORY  (activation history)" />
</Folder>
</Folder>
</Files>

### What the QNX run refused [#what-the-qnx-run-refused]

`demo_lifecycle` installs, upgrades, tampers and rolls back, and each line is checked:

```text title="lifecycle.txt (the refusals)"
activate planner 1.1.0 before verify           -> NOT_VERIFIED
verify   (one model byte flipped)              -> HASH_MISMATCH
verify   (signature byte flipped)              -> SIGNATURE_INVALID
verify   (manifest edited after signing)       -> SIGNATURE_INVALID
verify   (signed by an untrusted key)          -> SIGNATURE_INVALID
register (BOM not covered by a digest, F1)     -> INVALID_PACKAGE
register (path traversal in files[])           -> INVALID_PACKAGE
register (same identity, other content)        -> IDENTITY_CONFLICT
rollback planner to 1.1.0 (below the floor)    -> ROLLBACK_FORBIDDEN
```

## Timing admission [#timing-admission]

A signature says who made a model, not whether it is fast enough for the computer it lands on. A perception network that takes 8 ms where the frame allows 2 would miss deadlines from its first frame. So a deployment rule can give a model a time budget (`budget_us`), and activating a version first runs it here:

<Steps>
<Step>
The verified bytes of that exact version load into a separate model instance.
</Step>

<Step>
3 warm-up runs, then up to 300 timed runs on a zero input of the declared size: at most 1 s, never fewer than 20 runs, and stop at 20 if the median is already over.
</Step>

<Step>
If the p99 is over the budget, activation is refused with `BUDGET_EXCEEDED` and the active version stays. The model and its monitor are timed together, as every request runs them.
</Step>
</Steps>

```text title="admission.txt, QNX OS 8.0"
admission:  perception-xl 1.0.0 refused: p99 22 ms over the 2.0 ms budget; p50 16 ms, 20 runs
```

`perception-xl` is an 8.5-million-parameter network made for this test. perception 1.1.0 was admitted at a p99 of <Num of="lifecycle.adm11" />.

## Shadow mode: proving a new version on this car's inputs [#shadow-mode-proving-a-new-version-on-this-cars-inputs]

A signature says who built a model and the admission says it is fast enough. Neither says it answers right on the inputs this car sees. A shadow run does: `scoreai pkg shadow perception 1.1.0` loads the verified 1.1.0 beside the active 1.0.0, and from then on

- every request 1.0.0 answers is copied, complete, into a queue of 32 frames, so the requester never waits; a full queue drops the copy and counts it;
- a QM worker runs the copy on 1.1.0 with the time the client had given 1.0.0, and never sends the answer anywhere: it is compared with 1.0.0's, class by class;
- shadow frames run between real QM requests in slices of at most 2 ms, inside the workers' sporadic budget.

A deployment rule can make it mandatory: with `shadow_frames=500`, activating another version is refused (`SHADOW_PENDING`) until it has been compared on 500 frames.

<Stats items={[["lifecycle.shadow_n","scans compared during the QNX drive"],["lifecycle.shadow_agree","agreed on the class",{"unit":"%"}],["lifecycle.shadow_dropped","copies dropped"],["r.drive.shadow_p99_us","the shadow's run time, p99",{"unit":" µs"}]]} />

## The operating domain: is this input like the training data? [#the-operating-domain-is-this-input-like-the-training-data]

A neural network answers every input with the same confidence, including inputs unlike anything it was trained on. Perception was trained on ego speeds of 3 to 35 m/s; at 38.6 m/s it calls an obstacle that needs BRAKE "CLEAR", and nothing in its answer tells. So a package may carry what its model was trained on, `monitor/domain.aipm`, signed and hashed like the model:

- the trained bounds of every input, widened by 0.25% of the span;
- optionally a novelty network: an autoencoder whose reconstruction error, divided by its 99.9th percentile on the training data, is the novelty score. Above 1 means unlike the training data.

Each request is copied into the session's own state, checked, and the model runs on the copy, so it sees exactly the bytes that were checked. The reply carries the verdict and a detail: `OUTSIDE: ego_speed 38.62 m/s above the trained 35.08`. What happens next is the integrator's choice:

| | the model runs | the client gets |
|---|---|---|
| default (report) | yes | the answer and the verdict |
| `SCOREAI_F_IN_DOMAIN` on the request | no, if outside | `SCOREAI_EDOMAIN` and the detail |
| `monitor=enforce` in the deployment rule | no, if outside, for every client | `SCOREAI_EDOMAIN` and the detail |

In the drive the car slows and stops behind obstacles, below the trained speeds. Outside the domain a CLEAR is not used alone: the car moves only if a fixed rule on the scan finds no return in its lane within 20 m, and the dashboard says so. In the QNX drive <Num of="lifecycle.odd_flagged" /> answers were flagged and <Num of="lifecycle.odd_held" /> frames were held by that rule.

The gap the monitor found was closed the way a car would get the fix: perception 1.1.0, trained down to standstill, misses 8.5% of brakes at creeping speeds instead of 28%, and ships as a signed package with its own monitor, admitted on this computer, with a rollback to 1.0.0.