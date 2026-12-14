#!/bin/bash
# video/build.sh — Build the demo video from scripts, TTS and results.
#
# Usage: video/build.sh [RESULTS_DIR] [OUTPUT]
#   Default results: results/linux-20261213
#   Default output:  out/demo-1080p.mp4
#
# Requirements: ffmpeg, python3, pip packages gTTS + playwright
# Installs missing packages automatically.
#
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
RESULTS="${1:-$PROJECT_DIR/results/linux-20261213}"
OUTPUT="${2:-$PROJECT_DIR/out/demo-1080p.mp4}"

cd "$PROJECT_DIR"

echo "=== score-aip demo video builder ==="
echo "Results: $RESULTS"
echo "Output:  $OUTPUT"

# Check/install dependencies
command -v ffmpeg >/dev/null || { echo "ERROR: ffmpeg not found"; exit 1; }
python3 -c "from gtts import gTTS" 2>/dev/null || pip3 install --break-system-packages -q gTTS
python3 -c "import playwright" 2>/dev/null || pip3 install --break-system-packages -q playwright
python3 -m playwright install chromium 2>/dev/null || true

# Clean previous render
rm -rf video/rendered out/
mkdir -p video/rendered out/

# Build
python3 video/build_video.py --results "$RESULTS" --out "$OUTPUT"

echo ""
echo "Done. Video at: $OUTPUT"
