#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
root="$PWD"
state="${PW_STATE_ROOT:-$root}"
mkdir -p "$state"
if [[ $# -gt 0 && "$1" != -* ]]; then
    game="$(realpath -- "$1")"; shift
else
    game="$(cat "$state/game-path.txt" 2>/dev/null || true)"
fi
if [[ -z "$game" || ! -d "$game/Data" || ! -d "$game/Scripts" || ! -d "$game/Audio" ]]; then
    echo 'Supply your installed original game directory: bash play.sh "/path/to/Black & White"' >&2; exit 2
fi
engine="$root/runtime/bin/openblack"
[[ -x "$engine" ]] || { echo 'Missing runtime/bin/openblack' >&2; exit 2; }
printf '%s\n' "$game" > "$state/game-path.txt"
mkdir -p "$state/logs" "$state/texture-overrides/meshes" "$state/texture-overrides/terrain"
export PW_TEXTURE_ROOT="$state/texture-overrides"
export PW_FOAM_DEFAULT="$root/runtime/share/pw/water/Foam2.png"
export PW_CAMERA_CONTROLS="${PW_CAMERA_CONTROLS:-1}"
export PW_CAPTURE_HELPER="$root/pw_capture_video.py"
cd -- "$root/runtime/bin"
exec "$engine" -g "$game" "$@" > "$state/logs/latest.log" 2>&1
