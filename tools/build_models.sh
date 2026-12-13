#!/bin/sh
# Build the signed model packages in models/packages from the trained weights
# in models/src. Generates a fresh signing key in models/keys (never commit
# it) and puts its public half in models/trust/dev.pub.
#
# SPDX-License-Identifier: Apache-2.0
set -eu
cd "$(dirname "$0")/.."
OUT=models/packages
python3 tests/make_fixtures.py "$OUT" \
    models/src/perception-1.0.0/perception.aipw \
    models/src/planner-1.0.0/planner.aipl \
    models/src/planner-1.1.0/planner.aipl
mkdir -p models/keys models/trust
mv "$OUT"/keys/* models/keys/
rmdir "$OUT/keys"
mv "$OUT/trust/dev.pub" models/trust/dev.pub
rmdir "$OUT/trust"
rm -f "$OUT/stub-fast.txt"
mv "$OUT"/pkgs/* "$OUT"/
rmdir "$OUT/pkgs"
# perception 1.1.0: trained down to standstill (the gap 1.0.0's monitor found);
# rollback floor 1.0.0, so a rollback can return to it
python3 tools/aipkg.py build --name perception --version 1.1.0 --runtime "aip-native-mlp>=1.0.0" \
    --model models/src/perception-1.1.0/perception.aipw --input scan:float32:1,65 --output scores:float32:1,4 \
    --rollback-min 1.0.0 --key models/keys/dev.key --monitor models/src/perception-1.1.0/monitor.aipm \
    --out "$OUT/perception-1.1.0" > /dev/null
# perception-onnx 1.1.0: the same network exported to ONNX by the trainer, for
# the ONNX Runtime adapter (a QM runtime; models/deploy.conf)
python3 tools/aipkg.py build --name perception-onnx --version 1.1.0 --runtime "onnxruntime>=1.14.0" \
    --model models/src/perception-1.1.0/perception.onnx --input scan:float32:1,65 --output scores:float32:1,4 \
    --rollback-min 1.1.0 --key models/keys/dev.key --monitor models/src/perception-1.1.0/monitor.aipm \
    --out "$OUT/perception-onnx-1.1.0" > /dev/null
for p in "$OUT"/perception-* "$OUT"/planner-* "$OUT"/stub-*; do
    python3 tools/aipkg.py schema "$p"
    python3 tools/aipkg.py verify "$p" --pub models/trust/dev.pub
done
echo "packages in $OUT, trusted key models/trust/dev.pub, private key models/keys/ (do not commit)"
