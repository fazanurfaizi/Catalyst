#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${BUILD_DIR:-build}"
OUT_DIR="${OUT_DIR:-tests/golden}"
mkdir -p "$OUT_DIR"

# Startup / menu frame
"$BUILD_DIR/Catalyst" --scene menu --screenshot "$OUT_DIR/menu.ppm" --frames 10

# Gameplay with sprites/lights
"$BUILD_DIR/Catalyst" --scene playing --screenshot "$OUT_DIR/playing.ppm" --frames 30

# Later gameplay frame (animations / text settled)
"$BUILD_DIR/Catalyst" --scene playing --screenshot "$OUT_DIR/playing_late.ppm" --frames 120
