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

# Phase 0 golden cases A-D (Renderer::EndFrame branches)
"$BUILD_DIR/Catalyst" --scene case_a --screenshot "$OUT_DIR/case_a.ppm" --frames 3
"$BUILD_DIR/Catalyst" --scene case_b --screenshot "$OUT_DIR/case_b.ppm" --frames 3
"$BUILD_DIR/Catalyst" --scene case_c --screenshot "$OUT_DIR/case_c.ppm" --frames 3
"$BUILD_DIR/Catalyst" --scene case_d --screenshot "$OUT_DIR/case_d.ppm" --frames 3
