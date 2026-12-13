#!/usr/bin/env bash
set -euo pipefail
source_root="${1:-$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)}"
source_root="$(realpath -- "$source_root")"
game="${2:-$(cat "$source_root/game-path.txt" 2>/dev/null || true)}"
if [[ -z "$game" || ! -d "$game/Data" || ! -d "$game/Scripts" || ! -d "$game/Audio" ]]; then
    echo "Usage: bash install-desktop.sh /path/to/BW-PW /path/to/installed/game" >&2
    exit 2
fi
game="$(realpath -- "$game")"
[[ -f "$source_root/play.sh" && -x "$source_root/runtime/bin/openblack" ]] || { echo "Missing engine runtime" >&2; exit 2; }
dest="$HOME/.local/share/bw-pw/editor"
bin="$HOME/.local/bin"
apps="$HOME/.local/share/applications"
mkdir -p "$dest/runtime" "$dest/texture-overrides/meshes" "$dest/texture-overrides/terrain" "$bin" "$apps"
if [[ "$source_root" != "$dest" ]]; then
    cp -a "$source_root/runtime/." "$dest/runtime/"
    cp -a "$source_root/play.sh" "$dest/play.sh"
    for file in README.md HANDOFF.md runtime-dependencies.txt; do
        [[ ! -f "$source_root/$file" ]] || cp -a "$source_root/$file" "$dest/$file"
    done
    if [[ -d "$source_root/texture-overrides" ]]; then
        cp -an "$source_root/texture-overrides/." "$dest/texture-overrides/"
    fi
fi
printf '%s\n' "$game" > "$dest/game-path.txt"
cat > "$bin/bw-pw-editor" <<'LAUNCHER'
#!/usr/bin/env bash
set -euo pipefail
export PW_CAMERA_CONTROLS="${PW_CAMERA_CONTROLS:-1}"
exec bash "$HOME/.local/share/bw-pw/editor/play.sh" "$@"
LAUNCHER
chmod +x "$bin/bw-pw-editor"
cat > "$apps/bw-pw-editor.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Black & White - PW Editor
Comment=Pixelwolf OpenBlack development workbench
Exec="$bin/bw-pw-editor"
Icon=applications-games
Terminal=false
Categories=Game;Development;
StartupNotify=true
DESKTOP
chmod 644 "$apps/bw-pw-editor.desktop"
if command -v update-desktop-database >/dev/null; then update-desktop-database "$apps" || true; fi
echo "Installed Black & White - PW Editor. Existing textures and original game data are preserved."
