#!/usr/bin/env bash
# Build KorgAI for Linux and Windows.
# Requirements: g++ (Linux .so) and Zig via `python3 -m ziglang` (Windows dll).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
SRC="$ROOT/src/korgai.cpp"
INC="$ROOT/third_party/recoil"
OUT="$ROOT/dist/KorgAI/0.1.45"

mkdir -p "$OUT"
cp "$ROOT/data/AIInfo.lua" "$OUT/AIInfo.lua"
cp "$ROOT/data/AIOptions.lua" "$OUT/AIOptions.lua"

echo "building Linux libSkirmishAI.so"
g++ -std=c++17 -O2 -shared -fPIC -fvisibility=hidden \
    -I"$INC" -I"$INC/ExternalAI/Interface" \
    "$SRC" -o "$OUT/libSkirmishAI.so"

echo "building Windows SkirmishAI.dll (zig)"
python3 -m ziglang c++ -target x86_64-windows-gnu -std=c++17 -O2 -shared \
    -I"$INC" -I"$INC/ExternalAI/Interface" \
    "$SRC" -o "$OUT/SkirmishAI.dll"
rm -f "$OUT/SkirmishAI.pdb" "$OUT/korgai.lib" "$OUT/SkirmishAI.lib"

ls -lh "$OUT"
