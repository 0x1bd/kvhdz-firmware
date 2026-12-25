#!/bin/bash
# Checks that a BoxPro firmware file is complete
set -euo pipefail

file=$(realpath "$1")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"

tar xf "$file"
[ -s HDZBOXPRO_RX-*.bin ]
[ -s HDZBOXPRO_VA-*.bin ]
[ "$(wc -l < md5sums)" = 3 ]
md5sum -c --quiet md5sums
tar xf hdzgoggle_app_ota-*.tar
[ "$(md5sum < app.fex | cut -d' ' -f1)" = "$(cat app.fex.md5)" ]
echo "ok: $(basename "$file")"
