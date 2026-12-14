#!/usr/bin/env bash
set -euo pipefail
archive="$1"
output="$2"
digest="$(sha256sum "$archive" | cut -d ' ' -f 1)"
cat > "$output" <<'HEADER'
#!/usr/bin/env bash
set -euo pipefail
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
line="$(awk '/^__PW_PAYLOAD__$/ {print NR + 1; exit}' "$0")"
tail -n "+$line" "$0" > "$tmp/payload.tar.gz"
HEADER
printf 'echo "%s  $tmp/payload.tar.gz" | sha256sum -c -\n' "$digest" >> "$output"
cat >> "$output" <<'HEADER'
tar -xzf "$tmp/payload.tar.gz" -C "$tmp"
bash "$tmp/BW-PW/install-desktop.sh" "$tmp/BW-PW" "$@"
exit 0
__PW_PAYLOAD__
HEADER
cat "$archive" >> "$output"
chmod +x "$output"
