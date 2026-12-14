#!/usr/bin/env bash
set -euo pipefail
source_root="${1:-$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)}"
source_root="$(realpath -- "$source_root")"
exec python3 "$source_root/pw_manager.py" install "$source_root" "${2:-}"
