#!/usr/bin/env bash
# Installs KorgAI into a Beyond All Reason installation (Linux).
# Usage: ./install.sh [BAR data dir]
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SHORT=KorgAI
VERSION=0.1.43
PAYLOAD="$HERE/KorgAI/$VERSION"
if [ ! -f "$PAYLOAD/AIInfo.lua" ]; then
    PAYLOAD="$HERE/dist/KorgAI/$VERSION"
fi
if [ ! -f "$PAYLOAD/AIInfo.lua" ]; then
    echo "KorgAI payload missing" >&2
    exit 1
fi

if [ $# -ge 1 ]; then
    DATA="$1"
elif [ -n "${BAR_DATA:-}" ]; then
    DATA="$BAR_DATA"
elif [ -d "$HOME/.var/app/info.beyondallreason.bar/data/engine" ]; then
    DATA="$HOME/.var/app/info.beyondallreason.bar/data"
elif [ -d "$HOME/.local/state/Beyond All Reason/engine" ]; then
    DATA="$HOME/.local/state/Beyond All Reason"
else
    echo "Could not find BAR data dir. Pass it as the first argument." >&2
    exit 1
fi

ENGINE="${BAR_ENGINE:-$(find "$DATA/engine" -mindepth 1 -maxdepth 1 -type d -printf '%f\n' | sort -V | tail -1)}"
TARGET="$DATA/engine/$ENGINE/AI/Skirmish/$SHORT/$VERSION"
mkdir -p "$TARGET"
cp "$PAYLOAD/AIInfo.lua" "$PAYLOAD/AIOptions.lua" "$PAYLOAD/libSkirmishAI.so" "$TARGET/"
# Remove older installed KorgAI versions so only the current build is listed.
find "$DATA/engine/$ENGINE/AI/Skirmish/$SHORT" -mindepth 1 -maxdepth 1 -type d ! -name "$VERSION" -exec rm -rf {} + 2>/dev/null || true
touch "$DATA/devmode.txt"

IGL="$DATA/LuaMenu/Config/IGL_data.lua"
if [ -f "$IGL" ] && ! grep -Eq 'simpleAiList[[:space:]]*=[[:space:]]*false' "$IGL"; then
    cp "$IGL" "$IGL.before-korgai"
    if grep -Eq 'simpleAiList[[:space:]]*=[[:space:]]*true' "$IGL"; then
        sed -i -E 's/simpleAiList[[:space:]]*=[[:space:]]*true/simpleAiList = false/' "$IGL"
    elif grep -Eq '\["Chili lobby"\][[:space:]]*=[[:space:]]*\{' "$IGL"; then
        sed -i -E '0,/\["Chili lobby"\][[:space:]]*=[[:space:]]*\{/s//&\n\t\tsimpleAiList = false,/' "$IGL"
    fi
fi

echo "Installed KorgAI $VERSION into $TARGET"
echo "Start BAR and add AI: KorgAI v0.1.43"
